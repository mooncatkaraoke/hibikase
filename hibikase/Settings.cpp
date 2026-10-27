// SPDX-License-Identifier: GPL-2.0-or-later

#include "Settings.h"

#include <QByteArray>
#include <QDebug>
#include <QCoreApplication>
#include <QDir>
#include <QString>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#else
#include <QTextCodec>
#endif

QString Settings::GetDataPath()
{
    const QString path(QStringLiteral("data/"));

#ifdef Q_OS_DARWIN
    if (!QDir(path).exists())
        return QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/");
#endif

    return path;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
QStringDecoder Settings::GetLoadCodec(const QByteArray& data)
{
    QStringDecoder utf8(QStringDecoder::Utf8);

    // Call decode and convert to QString to try decoding.
    // We must convert to QString, otherwise the decoding doesn't actually happen.
    QString text = utf8.decode(data);

    // If decoding worked, use UTF-8.
    if (!utf8.hasError())
        return QStringDecoder(QStringDecoder::Utf8);

    // Otherwise, use a fallback.
    if (QStringDecoder::availableCodecs().contains(QStringLiteral("Windows-1252")))
        return QStringDecoder("Windows-1252");

    qWarning() << "Windows-1252 encoding is unavailable";
    return QStringDecoder(QStringDecoder::Latin1);
}

QStringEncoder Settings::GetSaveCodec()
{
    return QStringEncoder(QStringEncoder::Utf8);
}
#else
QTextCodec* Settings::GetLoadCodec(const QByteArray& data)
{
    QTextCodec::ConverterState state;
    QTextCodec* codec = QTextCodec::codecForName("UTF-8");
    const QString text = codec->toUnicode(data.constData(), data.size(), &state);

    // Fallback if the text isn't valid UTF-8
    if (state.invalidChars > 0)
        codec = QTextCodec::codecForName("Windows-1252");

    return codec;
}

QTextCodec* Settings::GetSaveCodec()
{
    return QTextCodec::codecForName("UTF-8");
}
#endif

Setting<qreal> Settings::timing_text_font_size{"TimingTextFontSize", "Font size in Timing/Text view", 14};
Setting<qreal> Settings::raw_font_size{"RawFontSize", "Font size in Raw view", 9};

Setting<int> Settings::audio_latency{"AudioLatency", "Audio latency (ms)", 0};
Setting<int> Settings::video_latency{"VideoLatency", "Video latency (ms)", 0};

Setting<qreal>* const Settings::REAL_SETTINGS[] = {
    &timing_text_font_size,
    &raw_font_size,
};

Setting<int>* const Settings::INT_SETTINGS[] = {
    &audio_latency,
    &video_latency,
};
