#include "audio/audio.h"
#include "core/timings.h"

#include <QtGlobal>
#include <cmath>

double audioLevelFromPcm16(const QByteArray &pcm, double previousLevel) {
    const qsizetype samples = pcm.size() / 2;
    if (samples <= 0)
        return previousLevel;
    double sum = 0.0;
    for (qsizetype i = 0; i < samples; ++i) {
        const qint16 sample = static_cast<qint16>(
            static_cast<quint8>(pcm.at(i * 2)) | (static_cast<quint8>(pcm.at(i * 2 + 1)) << 8));
        const double value = static_cast<double>(sample) / 32768.0;
        sum += value * value;
    }
    const double rms = std::sqrt(sum / static_cast<double>(samples));
    double db = rms > 1e-9 ? 20.0 * std::log10(rms) : -90.0;
    db = qBound(-45.0, db, -3.0);
    const double normalized = (db + 45.0) / 42.0;
    return previousLevel + 0.3 * (normalized - previousLevel);
}

ParecAudioCapture::ParecAudioCapture(QObject *parent) : AudioCapture(parent) {
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &ParecAudioCapture::readAvailable);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        m_stderr.append(m_process.readAllStandardError());
        if (m_stderr.size() > 4096)
            m_stderr = m_stderr.right(4096);
    });
    connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            &ParecAudioCapture::onFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &ParecAudioCapture::onError);
}

ParecAudioCapture::~ParecAudioCapture() {
    if (m_process.state() != QProcess::NotRunning) {
        m_stopping = true;
        m_process.kill();
        m_process.waitForFinished(Kivi::kTimings.audio.captureKill);
    }
}

void ParecAudioCapture::start(const QString &device) {
    stop();
    m_stopping = false;
    m_emittedError = false;
    m_stderr.clear();
    m_level = 0.0;
    QStringList args{
        QStringLiteral("--client-name=kivi"),
        QStringLiteral("--stream-name=Kivi dictation"),
        QStringLiteral("--rate=16000"),
        QStringLiteral("--format=s16le"),
        QStringLiteral("--channels=1"),
        QStringLiteral("--latency-msec=20"),
    };
    if (!device.isEmpty())
        args << QStringLiteral("--device=%1").arg(device);
    m_process.start(QStringLiteral("parec"), args);
}

void ParecAudioCapture::stop() {
    if (m_process.state() == QProcess::NotRunning)
        return;
    readAvailable();
    m_stopping = true;
    m_process.terminate();
    if (!m_process.waitForFinished(Kivi::kTimings.audio.captureStop)) {
        m_process.kill();
        m_process.waitForFinished(Kivi::kTimings.audio.captureKill);
    }
    emit finished();
}

void ParecAudioCapture::readAvailable() {
    const QByteArray data = m_process.readAllStandardOutput();
    if (data.isEmpty())
        return;
    emit chunk(data);
    m_level = audioLevelFromPcm16(data, m_level);
    emit levelChanged(m_level);
}

void ParecAudioCapture::onFinished(int exitCode, QProcess::ExitStatus status) {
    readAvailable();
    if (!m_stopping && !m_emittedError && (status != QProcess::NormalExit || exitCode != 0)) {
        m_emittedError = true;
        QString detail = QString::fromLocal8Bit(m_stderr).trimmed();
        if (detail.isEmpty())
            detail = tr("Microphone capture stopped unexpectedly.");
        emit error(detail);
    }
    emit finished();
}

void ParecAudioCapture::onError(QProcess::ProcessError processError) {
    if (m_stopping || m_emittedError)
        return;
    if (processError == QProcess::FailedToStart) {
        m_emittedError = true;
        emit error(tr("Could not start microphone capture. Make sure PipeWire/PulseAudio and parec are available."));
    }
}
