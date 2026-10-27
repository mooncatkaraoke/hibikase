// SPDX-License-Identifier: GPL-2.0-or-later

#include "AudioOutputWorker.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <type_traits>
#include <utility>

#include <QByteArray>
#include <QDebug>

#include "Settings.h"

constexpr int NOTIFY_INTERVAL_MS = 5;

AudioOutputWorker::AudioOutputWorker(std::unique_ptr<QIODevice> io_device, QObject* parent)
    : QObject(parent), m_io_device(std::move(io_device))
{
    qRegisterMetaType<std::chrono::microseconds>();
    qRegisterMetaType<PlaybackState>("PlaybackState");
}

void AudioOutputWorker::Initialize()
{
    QByteArray audio_bytes = m_io_device->readAll();
    m_io_device->close();
    m_io_device.reset();

    m_audio_file = std::make_unique<AudioFile>();
    QString result = m_audio_file->Load(audio_bytes);
    if (!result.isEmpty())
    {
        emit AudioOutputWorker::LoadFinished(result);
        return;
    }

    QAudioFormat float_format(m_audio_file->GetPCMFormat());
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    float_format.setSampleFormat(QAudioFormat::SampleFormat::Float);
#else
    float_format.setSampleSize(32);
    float_format.setSampleType(QAudioFormat::SampleType::Float);
#endif

    m_audio_sink = std::make_unique<QAudioSink>(float_format, this);
    m_notify_timer = std::make_unique<QTimer>();
    m_notify_timer->setSingleShot(true);

    m_stretcher_float_buffers.resize(float_format.channelCount());
    m_stretcher_float_buffers_pointers.resize(float_format.channelCount());

    m_stretcher = std::make_unique<RubberBand::RubberBandStretcher>(
                float_format.sampleRate(), float_format.channelCount(),
                RubberBand::RubberBandStretcher::Option::OptionProcessRealTime);

    // On macOS, the AudioOutputWorker could get stuck in a deadlock with a
    // stack-trace like:
    // - AudioOutputWorker::Play()
    //   - <Qt stackframes>
    //     - AudioOutputWorker::OnStateChanged()
    //       - AudioOutputWorker::PushSamplesToOutput()
    //         - <Qt stackframes>
    //           - QBasicMutex::lockInternal()
    // Apparently, the recursive handling of events causes Qt to attempt to lock
    // a mutex it already holds a lock on, hanging the thread.
    // Making the connection be queued fixes this.
    connect(m_audio_sink.get(), &QAudioSink::stateChanged, this,
            &AudioOutputWorker::OnStateChanged, Qt::ConnectionType::QueuedConnection);

    connect(m_notify_timer.get(), &QTimer::timeout, this, &AudioOutputWorker::OnNotify);

    emit LoadFinished(QString());
}

void AudioOutputWorker::Play()
{
    if (m_audio_sink->state() == QAudio::State::IdleState)
    {
        // "idle state" means the audio output ran out of samples to play.
        // In general this will immediately be resolved by pushing more samples
        // in the state-change callback, but there can be edge cases where this
        // does not happen. Pushing more samples should make the "Play" button
        // useful here.
    }
    else if (m_audio_sink->state() != QAudio::State::StoppedState)
    {
        m_audio_sink->resume();
    }
    else
    {
        m_start_offset = 0;
        m_current_offset = 0;
        m_last_seek_offset = 0;
        m_last_speed_change_offset = 0;

        m_output_buffer = m_audio_sink->start();
    }

    PushSamplesToOutput();
}

void AudioOutputWorker::Seek(std::chrono::microseconds to)
{
    const qint32 offset = m_audio_file->GetPCMFormat().bytesForDuration(to.count());
    m_start_offset += static_cast<qint32>((offset - m_current_offset) *
                                          m_stretcher->getTimeRatio());
    m_current_offset = offset;
    m_last_seek_offset = offset;

    // Make sure to emit at least one TimeUpdated after seeking. UpdateTime won't do it when suspended
    emit TimeUpdated(DurationForBytes(offset), m_audio_file->GetDuration());
}

void AudioOutputWorker::Pause()
{
    m_audio_sink->suspend();
}

void AudioOutputWorker::Stop()
{
    m_audio_sink->stop();
    m_audio_sink->reset();
    m_output_buffer = nullptr;
    m_stretcher->reset();
}

void AudioOutputWorker::SetSpeed(double slowdown)
{
    const qint32 duration = m_current_offset - m_last_speed_change_offset;
    m_start_offset -= static_cast<qint32>(duration * (m_stretcher->getTimeRatio() - 1));
    m_last_speed_change_offset = m_current_offset;

    m_stretcher->setTimeRatio(slowdown);
}

template <typename T>
static void SeparateChannels(const T* in, std::vector<std::vector<float>>* out)
{
    static_assert(std::is_integral<T>() && std::is_signed<T>(), "Incompatible type");
    const float scale = 1.0f / (std::numeric_limits<T>::max() + 1.0f);

    for (size_t i = 0; i < out->size(); ++i)
    {
        const T* ptr = in + i;
        for (size_t j = 0; j < (*out)[i].size(); ++j)
        {
            (*out)[i][j] = *ptr * scale;
            ptr += out->size();
        }
    }
}

static void InterleaveChannels(const std::vector<std::vector<float>>& in, float* out)
{
    for (size_t i = 0; i < in.size(); ++i)
    {
        float* ptr = out + i;
        for (size_t j = 0; j < in[i].size(); ++j)
        {
            *ptr = in[i][j];
            ptr += in.size();
        }
    }
}

bool AudioOutputWorker::PushSamplesToStretcher()
{
    const QByteArray& audio_buffer = m_audio_file->GetPCMBuffer()->data();
    if (m_current_offset >= audio_buffer.size())
        return false;

    const size_t bytes_per_frame = m_audio_file->GetPCMFormat().bytesPerFrame();
    const size_t frames = std::min<size_t>((audio_buffer.size() - m_current_offset) / bytes_per_frame,
                                           m_stretcher->getSamplesRequired());
    for (size_t i = 0; i < m_stretcher_float_buffers.size(); ++i)
    {
        m_stretcher_float_buffers[i].resize(frames);
        m_stretcher_float_buffers_pointers[i] = m_stretcher_float_buffers[i].data();
    }

    const size_t bytes_per_sample = bytes_per_frame / m_stretcher_float_buffers.size();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    Q_ASSERT(bytes_per_sample == 2 &&
             m_audio_file->GetPCMFormat().sampleFormat() == QAudioFormat::SampleFormat::Int16);
#else
    Q_ASSERT(bytes_per_sample == 2 &&
             m_audio_file->GetPCMFormat().sampleType() == QAudioFormat::SampleType::SignedInt);
#endif
    SeparateChannels(reinterpret_cast<const int16_t*>(audio_buffer.data() + m_current_offset),
                     &m_stretcher_float_buffers);

    m_current_offset += frames * bytes_per_frame;
    const bool final = m_current_offset == audio_buffer.size();
    m_stretcher->process(m_stretcher_float_buffers_pointers.data(), frames, final);

    return true;
}

void AudioOutputWorker::PushSamplesToOutput()
{
    // Handle race condition where there are queued events that trigger pushing
    // samples, but the audio has already been stopped.
    if (!m_output_buffer)
        return;

    do
    {
        const size_t bytes_per_frame = m_audio_sink->format().bytesPerFrame();
        size_t frames = std::min<size_t>(m_audio_sink->bytesFree() / bytes_per_frame,
                                         m_stretcher->available());
        if (frames == 0)
            continue;

        for (size_t i = 0; i < m_stretcher_float_buffers.size(); ++i)
        {
            m_stretcher_float_buffers[i].resize(frames);
            m_stretcher_float_buffers_pointers[i] = m_stretcher_float_buffers[i].data();
        }

        frames = m_stretcher->retrieve(m_stretcher_float_buffers_pointers.data(), frames);
        if (frames == 0)
            continue;

        m_stretcher_buffer.resize(frames * bytes_per_frame);
        InterleaveChannels(m_stretcher_float_buffers, reinterpret_cast<float*>(m_stretcher_buffer.data()));

        m_output_buffer->write(m_stretcher_buffer.data(), m_stretcher_buffer.size());
    } while (m_audio_sink->bytesFree() && PushSamplesToStretcher());

    if (m_current_offset == m_audio_file->GetPCMBuffer()->size())
        Stop();

    UpdateTime();
}

std::chrono::microseconds AudioOutputWorker::DurationForBytes(qint32 bytes)
{
    return std::chrono::microseconds((bytes < 0 ? -1 : 1) *
                                     m_audio_file->GetPCMFormat().durationForBytes(std::abs(bytes)));
}

void AudioOutputWorker::OnNotify()
{
    PushSamplesToOutput();
}

void AudioOutputWorker::UpdateTime()
{
    const qint64 stretcher_latency_us = m_audio_sink->format().durationForFrames(
            static_cast<qint32>(m_stretcher->getLatency()));
    const std::chrono::milliseconds setting_latency(
            Settings::audio_latency.Get() - Settings::video_latency.Get());

    const std::chrono::microseconds time = DurationForBytes(m_start_offset) - setting_latency +
            std::chrono::microseconds(m_audio_sink->processedUSecs() - stretcher_latency_us);

    const std::chrono::microseconds last_speed_change = DurationForBytes(m_last_speed_change_offset);
    const std::chrono::microseconds scaled_time = last_speed_change +
            std::chrono::microseconds(static_cast<long long>(
                    (time - last_speed_change).count() / m_stretcher->getTimeRatio()));

    const std::chrono::microseconds last_seek = DurationForBytes(m_last_seek_offset);

    emit TimeUpdated(std::max(scaled_time, last_seek), m_audio_file->GetDuration());

    if (m_audio_sink->state() == QAudio::State::ActiveState)
        m_notify_timer->start(std::chrono::milliseconds(NOTIFY_INTERVAL_MS));
}

void AudioOutputWorker::OnStateChanged(QAudio::State state)
{
#define CASE(n) case QAudio::State::n: qDebug() << "QAudioSink state change:" << #n; break
    switch (state)
    {
        CASE(IdleState);
        CASE(ActiveState);
        CASE(StoppedState);
        CASE(SuspendedState);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        CASE(InterruptedState);
#endif
    }
#undef CASE

    // A transition to IdleState from ActiveState means a buffer underrun. When
    // this happens we'll stop receiving `notify` events which normally drive
    // our sample-pushing, so if we don't push more here, the audio will stop.
    if (m_output_buffer && state == QAudio::State::IdleState)
    {
        qInfo() << "Audio playback buffer underrun, pushing more samples.";
        PushSamplesToOutput();
        state = m_audio_sink->state(); // hopefully it's now Active again
    }

    PlaybackState simplified_state;
    switch (state)
    {
    case QAudio::State::ActiveState: // Normal playback
        simplified_state = PlaybackState::Playing;
        break;
    case QAudio::State::SuspendedState:
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    case QAudio::State::InterruptedState:
#endif
    case QAudio::State::IdleState:   // Buffer underrun that wasn't fixed above
        simplified_state = PlaybackState::Paused;
        break;
    case QAudio::State::StoppedState:
        simplified_state = PlaybackState::Stopped;
        break;
    }

    emit PlaybackStateChanged(simplified_state);
}
