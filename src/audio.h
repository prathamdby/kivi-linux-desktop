#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>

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

// Captures through PipeWire/PulseAudio's `parec`, which resamples the chosen
// source to the exact format the Kivi service expects.
class ParecAudioCapture : public AudioCapture {
    Q_OBJECT

public:
    explicit ParecAudioCapture(QObject *parent = nullptr);
    ~ParecAudioCapture() override;

    void start(const QString &device) override;
    void stop() override;

private:
    void readAvailable();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onError(QProcess::ProcessError error);

    QProcess m_process;
    QByteArray m_stderr;
    bool m_stopping = false;
    bool m_emittedError = false;
    double m_level = 0.0;
};
