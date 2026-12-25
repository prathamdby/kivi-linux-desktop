#pragma once

#include "audio/parec_log.h"
#include "core/timings.h"

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

// Cue level for a PCM16 chunk using Kivi's -45..-3 dB window and 0.3 EMA.
double audioLevelFromPcm16(const QByteArray &pcm, double previousLevel);

// Microphone capture producing 16 kHz mono signed-16-bit little-endian PCM.
class AudioCapture : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void start(const QString &device) = 0;
    virtual void stop() = 0;

signals:
    void chunk(const QByteArray &pcm);
    void levelChanged(double level);
    void error(const QString &message);
    void finished();
};

// Captures every channel of the chosen source through PipeWire/PulseAudio's
// `parec`, which resamples them to 16 kHz, and mixes them to mono. The sound
// server's own mix averages the channels or leaves some out.
class ParecAudioCapture : public AudioCapture {
    Q_OBJECT

public:
    explicit ParecAudioCapture(QObject *parent = nullptr, const Kivi::Timings &timings = Kivi::kTimings);
    ~ParecAudioCapture() override;

    void start(const QString &device) override;
    void stop() override;

private:
    void readAvailable();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onError(QProcess::ProcessError error);
    void fail(const QString &why); // parec's own reason wins over `why`
    static QString unknownFormat();

    const Kivi::Timings &m_timings;
    QProcess m_process;
    kivi::audio::ParecLog m_log;
    QByteArray m_unmixed; // held until the channel count and whole frames are there
    QTimer m_formatTimer;
    bool m_stopping = false;
    bool m_emittedError = false;
    double m_level = 0.0;
};
