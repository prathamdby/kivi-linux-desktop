#include "audio/audio.h"

#include "audio/downmix.h"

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

QString ParecAudioCapture::unknownFormat() {
    return tr("Kivi could not tell how many channels your microphone has. Choose another microphone in Settings.");
}

namespace {

// The messages ParecLog reads change with the language and with PULSE_LOG and its relatives.
QProcessEnvironment plainMessages() {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QStringList names = environment.keys();
    for (const QString &name : names) {
        if (name.startsWith(QLatin1StringView("PULSE_LOG")))
            environment.remove(name);
    }
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    return environment;
}

} // namespace

ParecAudioCapture::ParecAudioCapture(QObject *parent, const Kivi::Timings &timings)
    : AudioCapture(parent), m_timings(timings) {
    m_process.setProcessEnvironment(plainMessages());
    m_formatTimer.setSingleShot(true);
    connect(&m_formatTimer, &QTimer::timeout, this, [this] { fail(unknownFormat()); });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &ParecAudioCapture::readAvailable);
    connect(&m_process, &QProcess::readyReadStandardError, this, &ParecAudioCapture::readAvailable);
    connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            &ParecAudioCapture::onFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &ParecAudioCapture::onError);
}

ParecAudioCapture::~ParecAudioCapture() {
    if (m_process.state() != QProcess::NotRunning) {
        m_process.disconnect(this);
        m_process.kill();
        m_process.waitForFinished(m_timings.audio.captureKill);
    }
}

void ParecAudioCapture::start(const QString &device) {
    stop();
    m_stopping = false;
    m_emittedError = false;
    m_log = {};
    m_unmixed.clear();
    m_level = 0.0;
    QStringList args{
        QStringLiteral("--client-name=kivi"),
        QStringLiteral("--stream-name=Kivi dictation"),
        QStringLiteral("--rate=16000"),
        QStringLiteral("--format=s16le"),
        QStringLiteral("--fix-channels"), // the source's own
        QStringLiteral("--verbose"),      // says how many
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
    if (!m_process.waitForFinished(m_timings.audio.captureStop)) {
        m_process.kill();
        m_process.waitForFinished(m_timings.audio.captureKill);
    }
    emit finished();
}

void ParecAudioCapture::readAvailable() {
    m_log.read(m_process.readAllStandardError());
    const QByteArray data = m_process.readAllStandardOutput();
    if (m_emittedError)
        return;
    m_unmixed.append(data);
    const std::optional<int> channels = m_log.channels();
    if (!channels) {
        if (!m_unmixed.isEmpty() && !m_formatTimer.isActive())
            m_formatTimer.start(m_timings.audio.captureFormat);
        return;
    }
    m_formatTimer.stop();
    const qsizetype frameBytes = *channels * qsizetype(sizeof(qint16));
    const qsizetype whole = m_unmixed.size() - m_unmixed.size() % frameBytes;
    if (whole == 0)
        return;
    const QByteArray mono = kivi::audio::mixToMono(m_unmixed.first(whole), *channels);
    m_unmixed.remove(0, whole);
    m_level = audioLevelFromPcm16(mono, m_level);
    const double level = m_level;
    emit chunk(mono);
    emit levelChanged(level);
}

void ParecAudioCapture::fail(const QString &why) {
    if (m_emittedError)
        return;
    m_emittedError = true;
    m_formatTimer.stop();
    const QString problem = m_log.problem();
    emit error(problem.isEmpty() ? why : problem);
}

void ParecAudioCapture::onFinished(int exitCode, QProcess::ExitStatus status) {
    readAvailable();
    m_formatTimer.stop();
    if (!m_stopping && (status != QProcess::NormalExit || exitCode != 0))
        fail(tr("Microphone capture stopped unexpectedly."));
    else if (!m_log.channels() && !m_unmixed.isEmpty())
        fail(unknownFormat());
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
