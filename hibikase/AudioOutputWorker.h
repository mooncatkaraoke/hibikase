// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <chrono>
#include <memory>
#include <vector>

#include <QIODevice>
#include <QTimer>
#include <QObject>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioSink>
#include <QtAudio>
#else
#include <QAudio>
#include <QAudioOutput>
#define QAudioSink QAudioOutput
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
#include <atomic>

#include <QSpan>
#endif

#include <RubberBandStretcher.h>

#include "AudioFile.h"

// When using AudioOutputWorker, there are three relevant threads:
//
// 1. The thread that creates the AudioOutputWorker. This is normally the application's main thread.
//    This thread has to move the AudioOutputWorker to a new thread ("the AudioOutputWorker thread")
//    after creation.
//
// 2. The AudioOutputWorker thread. All of AudioOutputWorker's code must run on this thread unless
//    otherwise specified. Callers can use e.g. QMetaObject::invokeMethod to ensure that calls
//    happen on this thread.
//
// 3. The audio thread. If m_using_callback_api is true, this is a separate thread that gets created
//    by Qt itself or by the operating system. If not, this is the same thread as the
//    AudioOutputWorker thread. Callers of AudioOutputWorker don't have to think about this thread.

class AudioOutputWorker final : public QObject
{
    Q_OBJECT

public:
    explicit AudioOutputWorker(std::unique_ptr<QIODevice> io_device, QObject* parent = nullptr);

    enum class PlaybackState
    {
        Stopped,
        Paused,
        Playing,
    };

public slots:
    void Initialize();
    void Play();
    void Seek(std::chrono::microseconds to);
    void Pause();
    void Stop();
    void SetSpeed(double slowdown);

signals:
    void LoadFinished(QString error);
    void PlaybackStateChanged(PlaybackState state);
    void TimeUpdated(std::chrono::microseconds current, std::chrono::microseconds length);

private slots:
    void OnNotify();
    void OnStateChanged(QAudio::State state);

private:
    // These methods are for the audio thread only
    void SeekOnAudioThread(qint32 offset);
    void SetSpeedOnAudioThread(double slowdown);
    bool PushSamplesToStretcher();
    void PushSamplesToOutput();
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    void PushSamplesCallback(QSpan<float> interleaved_audio_buffer);
#endif
    void StoreLastPlayed(std::chrono::microseconds total_time_played);
    std::chrono::microseconds DurationForBytes(qint32 bytes);

    // This method is for the AudioOutputWorker thread
    void UpdateTime();

    std::unique_ptr<QIODevice> m_io_device;
    std::unique_ptr<AudioFile> m_audio_file;
    std::unique_ptr<QTimer> m_notify_timer;
    std::unique_ptr<RubberBand::RubberBandStretcher> m_stretcher;
    std::unique_ptr<QAudioSink> m_audio_sink;
    std::vector<char> m_stretcher_buffer;
    std::vector<std::vector<float>> m_stretcher_float_buffers;
    std::vector<float*> m_stretcher_float_buffers_pointers;
    QIODevice* m_output_buffer = nullptr;
    std::chrono::microseconds m_last_seek;

    // These variables are for the audio thread only
    qint32 m_start_offset;
    qint32 m_current_offset;
    qint32 m_last_speed_change_offset;
    qint32 m_frames_pushed;

#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    // These variables are used for communication between
    // the AudioOutputWorker thread and the audio thread
    std::atomic<std::chrono::microseconds> m_last_played;
    std::atomic<qint32> m_requested_seek_offset;
    std::atomic<double> m_requested_speed{-1.0};

    bool m_using_callback_api = false;
#else
    // These variables are used for communication between
    // the AudioOutputWorker thread and the audio thread
    std::chrono::microseconds m_last_played;
    qint32 m_requested_seek_offset;
    double m_requested_speed{-1.0};

    static constexpr bool m_using_callback_api = false;
#endif
};

Q_DECLARE_METATYPE(std::chrono::microseconds)
Q_DECLARE_METATYPE(AudioOutputWorker::PlaybackState)
