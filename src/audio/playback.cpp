#include "audio/playback.h"

#include "core/timings.h"
#include "core/paths.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QVariant>

#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

namespace Kivi {

namespace {

const QString kMuffleSink = QStringLiteral("kivi_muffle");
const QString kMprisPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
constexpr int kLowerPercent = 30;

QString property(const SinkInputInfo &input, const char *name) {
    return input.properties.value(QString::fromLatin1(name)).trimmed();
}

QString unquote(QString value) {
    value = value.trimmed();
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"'))
        && value.endsWith(QLatin1Char('"'))) {
        value = value.mid(1, value.size() - 2);
        value.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        value.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
    }
    return value;
}

struct CommandResult {
    bool ok = false;
    QByteArray out;
};

QString mprisPlaybackStatus(QDBusConnection &bus, const QString &service) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        service, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message << QStringLiteral("org.mpris.MediaPlayer2.Player")
            << QStringLiteral("PlaybackStatus");
    const QDBusMessage reply = bus.call(message, QDBus::Block, Kivi::kTimings.audio.busCall);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    const QVariant value = reply.arguments().at(0).value<QDBusVariant>().variant();
    return value.toString();
}

bool mprisCall(QDBusConnection &bus, const QString &service, const QString &method) {
    const QDBusMessage message = QDBusMessage::createMethodCall(
        service, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"), method);
    const QDBusMessage reply = bus.call(message, QDBus::Block, Kivi::kTimings.audio.busSlowCall);
    return reply.type() != QDBusMessage::ErrorMessage;
}

} // namespace

PlaybackMode playbackModeFromString(const QString &value) {
    const QString normalized = value.trimmed().toLower();
    if (normalized == QLatin1String("lower"))
        return PlaybackMode::Lower;
    if (normalized == QLatin1String("mute"))
        return PlaybackMode::Mute;
    if (normalized == QLatin1String("pause"))
        return PlaybackMode::Pause;
    if (normalized == QLatin1String("muffle"))
        return PlaybackMode::Muffle;
    return PlaybackMode::KeepPlaying;
}

QString playbackModeKey(PlaybackMode mode) {
    switch (mode) {
    case PlaybackMode::Lower:
        return QStringLiteral("lower");
    case PlaybackMode::Mute:
        return QStringLiteral("mute");
    case PlaybackMode::Pause:
        return QStringLiteral("pause");
    case PlaybackMode::Muffle:
        return QStringLiteral("muffle");
    case PlaybackMode::KeepPlaying:
        return QStringLiteral("keepPlaying");
    }
    return QStringLiteral("keepPlaying");
}

class PlaybackWorker : public QObject {
public:
    PlaybackWorker(QString configPath, QString controlPath, QString pluginPath)
        : m_configPath(std::move(configPath)),
          m_controlPath(std::move(controlPath)),
          m_pluginPath(std::move(pluginPath)) {
        m_pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
        m_pipewire = QStandardPaths::findExecutable(QStringLiteral("pipewire"));
    }

    ~PlaybackWorker() override { shutdown(); }

    void startup() {
        cleanupStaleRoutes();
    }

    void apply(PlaybackMode mode, bool active) {
        if (mode == m_mode && active == m_active)
            return;
        const bool wasMuffle = m_mode == PlaybackMode::Muffle;
        m_mode = mode;
        m_active = active;
        if (mode == PlaybackMode::Muffle && !wasMuffle)
            m_filterBackoffMs = 0;
        releaseTransient();

        if (mode == PlaybackMode::Muffle) {
            if (!ensureFilter()) {
                m_routing = false;
                return;
            }
            m_routing = true;
            scanAndRoute();
            return;
        }

        if (m_routing) {
            restoreRoutedStreams();
            m_routing = false;
        }
        if (wasMuffle || m_filter)
            stopFilter();

        if (!m_active)
            return;
        switch (mode) {
        case PlaybackMode::Lower:
            scanLower();
            break;
        case PlaybackMode::Mute:
            scanMute();
            break;
        case PlaybackMode::Pause:
            pausePlayingPlayers();
            break;
        case PlaybackMode::KeepPlaying:
        case PlaybackMode::Muffle:
            break;
        }
    }

    void scan() {
        if (m_mode == PlaybackMode::Muffle) {
            if (!ensureFilter()) {
                m_routing = false;
                return;
            }
            m_routing = true;
            scanAndRoute();
            return;
        }
        if (!m_active)
            return;
        if (m_mode == PlaybackMode::Lower)
            scanLower();
        else if (m_mode == PlaybackMode::Mute)
            scanMute();
        else if (m_mode == PlaybackMode::Pause)
            pausePlayingPlayers();
    }

    void shutdown() {
        m_active = false;
        releaseTransient();
        restoreRoutedStreams();
        m_routing = false;
        stopFilter();
    }

private:
    CommandResult run(const QString &program, const QStringList &args, int timeoutMs = Kivi::kTimings.audio.command) {
        CommandResult result;
        if (program.isEmpty())
            return result;
        QProcess process;
        process.start(program, args);
        if (!process.waitForStarted(Kivi::kTimings.audio.commandStart))
            return result;
        if (!process.waitForFinished(timeoutMs)) {
            process.kill();
            process.waitForFinished(Kivi::kTimings.audio.commandKill);
            return result;
        }
        result.out = process.readAllStandardOutput();
        result.ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
        return result;
    }

    QVector<SinkInputInfo> listInputs() {
        const CommandResult result = run(m_pactl, {QStringLiteral("list"),
                                                   QStringLiteral("sink-inputs")});
        return result.ok ? parseSinkInputs(result.out) : QVector<SinkInputInfo>();
    }

    bool sinkExists(const QString &name) {
        const CommandResult result = run(m_pactl, {QStringLiteral("list"), QStringLiteral("sinks"),
                                                   QStringLiteral("short")});
        return result.ok && parseSinkNames(result.out).values().contains(name);
    }

    QHash<int, QString> sinkNames() {
        const CommandResult result = run(m_pactl, {QStringLiteral("list"), QStringLiteral("sinks"),
                                                   QStringLiteral("short")});
        return result.ok ? parseSinkNames(result.out) : QHash<int, QString>();
    }

    QString defaultSink() {
        CommandResult result = run(m_pactl, {QStringLiteral("get-default-sink")});
        if (result.ok) {
            const QString name = QString::fromUtf8(result.out).trimmed();
            if (!name.isEmpty())
                return name;
        }
        result = run(m_pactl, {QStringLiteral("info")});
        if (result.ok) {
            for (const QString &line : QString::fromUtf8(result.out).split(QLatin1Char('\n'))) {
                const QString trimmed = line.trimmed();
                if (trimmed.startsWith(QStringLiteral("Default Sink:")))
                    return trimmed.mid(QStringLiteral("Default Sink:").size()).trimmed();
            }
        }
        return {};
    }

    bool ensureConfigFile() {
        if (m_configPath.isEmpty())
            return false;
        QString escaped = m_pluginPath;
        escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
        escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        const QString config = QStringLiteral(
            "# Kivi Muffle filter chain. Control file: %1\n"
            "context.properties = { cpu.zero.denormals = true }\n"
            "context.modules = [\n"
            "  { name = libpipewire-module-rt args = { } flags = [ ifexists nofail ] }\n"
            "  { name = libpipewire-module-protocol-native }\n"
            "  { name = libpipewire-module-client-node }\n"
            "  { name = libpipewire-module-adapter }\n"
            "  { name = libpipewire-module-filter-chain\n"
            "    args = {\n"
            "      node.description = \"Kivi Muffle\"\n"
            "      media.name = \"Kivi Muffle\"\n"
            "      filter.graph = {\n"
            "        nodes = [ { type = ladspa name = muffle plugin = \"%2\" label = kivi_muffle "
            "control = { \"Duck\" = 0.0 } } ]\n"
            "        inputs = [ \"muffle:In L\" \"muffle:In R\" ]\n"
            "        outputs = [ \"muffle:Out L\" \"muffle:Out R\" ]\n"
            "      }\n"
            "      audio.channels = 2\n"
            "      audio.position = [ FL FR ]\n"
            "      capture.props = {\n"
            "        node.name = \"kivi_muffle\"\n"
            "        media.class = Audio/Sink\n"
            "        node.virtual = true\n"
            "        node.link-group = \"kivi-muffle\"\n"
            "        filter.smart = true\n"
            "        filter.smart.name = \"kivi-muffle\"\n"
            "        state.restore-props = false\n"
            "      }\n"
            "      playback.props = {\n"
            "        node.name = \"kivi_muffle_output\"\n"
            "        node.passive = true\n"
            "        node.link-group = \"kivi-muffle\"\n"
            "        state.restore-props = false\n"
            "      }\n"
            "    }\n"
            "  }\n"
            "]\n").arg(m_controlPath, escaped);
        QSaveFile file(m_configPath);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        if (file.write(config.toUtf8()) < 0)
            return false;
        return file.commit();
    }

    bool ensureFilter() {
        if (m_filterBackoffMs > 0 && m_filterBackoffTimer.isValid()
            && m_filterBackoffTimer.elapsed() < m_filterBackoffMs) {
            return false;
        }
        if (m_pactl.isEmpty() || m_pipewire.isEmpty()) {
            if (!m_warnedUnavailable) {
                qWarning("Kivi audio playback control requires PipeWire and pactl.");
                m_warnedUnavailable = true;
            }
            return failFilter();
        }
        if (sinkExists(kMuffleSink)) {
            m_filterBackoffMs = 0;
            return true;
        }
        if (m_pluginPath.isEmpty() || !QFileInfo::exists(m_pluginPath)) {
            if (!m_warnedMissingPlugin) {
                qWarning("Kivi Muffle plugin is missing: %s", qPrintable(m_pluginPath));
                m_warnedMissingPlugin = true;
            }
            return failFilter();
        }
        if (!ensureConfigFile())
            return failFilter();

        if (!m_filter)
            m_filter = new QProcess(this);
        if (m_filter->state() == QProcess::NotRunning) {
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("KIVI_MUFFLE_CONTROL"), m_controlPath);
            m_filter->setProcessEnvironment(environment);
            m_filter->setStandardOutputFile(QProcess::nullDevice());
            m_filter->setStandardErrorFile(QProcess::nullDevice());
            m_filter->setChildProcessModifier([] {
                ::prctl(PR_SET_PDEATHSIG, SIGTERM);
            });
            m_filter->start(m_pipewire, {QStringLiteral("-c"), m_configPath});
            if (!m_filter->waitForStarted(Kivi::kTimings.audio.filterStart)) {
                qWarning("Kivi Muffle filter process could not start.");
                return failFilter();
            }
        }

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < Kivi::kTimings.audio.filterSettle) {
            if (sinkExists(kMuffleSink)) {
                m_filterBackoffMs = 0;
                return true;
            }
            if (m_filter->state() == QProcess::NotRunning)
                break;
            QThread::msleep(Kivi::kTimings.audio.filterPoll);
        }
        qWarning("Kivi Muffle filter did not create its sink.");
        if (m_filter && m_filter->state() != QProcess::NotRunning && !sinkExists(kMuffleSink))
            stopFilter();
        return failFilter();
    }

    bool failFilter() {
        m_filterBackoffTimer.restart();
        m_filterBackoffMs = m_filterBackoffMs <= 0 ? Kivi::kTimings.audio.filterBackoff : qMin(Kivi::kTimings.audio.filterBackoffMax, m_filterBackoffMs * 2);
        return false;
    }

    void cleanupStaleRoutes() {
        const QVector<SinkInputInfo> inputs = listInputs();
        if (inputs.isEmpty())
            return;
        const QHash<int, QString> names = sinkNames();
        const QString target = defaultSink();
        if (target.isEmpty() || target == kMuffleSink)
            return;
        for (const SinkInputInfo &input : inputs) {
            if (names.value(input.sinkId) != kMuffleSink)
                continue;
            if (isEligibleBackgroundStream(input, static_cast<qint64>(::getpid())))
                moveStream(input.id, target);
        }
    }

    void stopFilter() {
        if (!m_filter)
            return;
        m_filter->disconnect();
        if (m_filter->state() != QProcess::NotRunning) {
            m_filter->terminate();
            if (!m_filter->waitForFinished(Kivi::kTimings.audio.filterStop)) {
                m_filter->kill();
                m_filter->waitForFinished(Kivi::kTimings.audio.filterStop);
            }
        }
        delete m_filter;
        m_filter = nullptr;
    }

    bool moveStream(int id, const QString &sink) {
        const CommandResult result = run(m_pactl, {QStringLiteral("move-sink-input"),
                                                   QString::number(id), sink});
        return result.ok;
    }

    bool setStreamVolume(int id, const QVector<int> &volumes) {
        if (volumes.isEmpty())
            return true;
        QStringList args{QStringLiteral("set-sink-input-volume"), QString::number(id)};
        for (int volume : volumes)
            args << QString::number(volume);
        return run(m_pactl, args).ok;
    }

    bool setStreamMute(int id, bool mute) {
        return run(m_pactl, {QStringLiteral("set-sink-input-mute"), QString::number(id),
                             mute ? QStringLiteral("1") : QStringLiteral("0")}).ok;
    }

    void scanAndRoute() {
        const QVector<SinkInputInfo> inputs = listInputs();
        const QHash<int, QString> names = sinkNames();
        const QString currentDefault = defaultSink();
        if (!currentDefault.isEmpty() && currentDefault != kMuffleSink)
            m_defaultSink = currentDefault;

        QSet<int> alive;
        for (const SinkInputInfo &input : inputs) {
            alive.insert(input.id);
            const QString sinkName = names.value(input.sinkId);
            if (m_origins.contains(input.id)) {
                if (sinkName != kMuffleSink)
                    m_origins.remove(input.id);
                continue;
            }
            if (sinkName != kMuffleSink
                && sinkName.contains(QStringLiteral("muffle"), Qt::CaseInsensitive)) {
                if (!m_warnedOtherMuffle) {
                    qWarning("Kivi Muffle skipped streams routed through another muffle sink (%s). "
                             "Turn off the other app's muffle mode so Kivi can manage playback.",
                             qPrintable(sinkName));
                    m_warnedOtherMuffle = true;
                }
                continue;
            }
            if (!isEligibleBackgroundStream(input, static_cast<qint64>(::getpid())))
                continue;
            if (sinkName == kMuffleSink) {
                m_origins.insert(input.id, m_defaultSink);
                continue;
            }
            if (moveStream(input.id, kMuffleSink))
                m_origins.insert(input.id, sinkName);
        }

        const auto tracked = m_origins.keys();
        for (int id : tracked) {
            if (!alive.contains(id))
                m_origins.remove(id);
        }
    }

    void restoreRoutedStreams() {
        if (m_origins.isEmpty())
            return;
        const auto origins = m_origins;
        m_origins.clear();
        for (auto it = origins.cbegin(); it != origins.cend(); ++it) {
            QString target = it.value();
            if (target.isEmpty() || target == kMuffleSink)
                target = m_defaultSink;
            if (target.isEmpty() || target == kMuffleSink)
                continue;
            if (!moveStream(it.key(), target) && m_defaultSink != kMuffleSink
                && !m_defaultSink.isEmpty() && m_defaultSink != target) {
                moveStream(it.key(), m_defaultSink);
            }
        }
    }

    void scanLower() {
        const QVector<SinkInputInfo> inputs = listInputs();
        QSet<int> alive;
        for (const SinkInputInfo &input : inputs) {
            alive.insert(input.id);
            if (m_savedVolumes.contains(input.id))
                continue;
            if (!isEligibleBackgroundStream(input, static_cast<qint64>(::getpid())))
                continue;
            if (input.channelVolumes.isEmpty())
                continue;
            QVector<int> lowered;
            lowered.reserve(input.channelVolumes.size());
            for (int volume : input.channelVolumes)
                lowered.append(std::max(1, (volume * kLowerPercent + 50) / 100));
            if (setStreamVolume(input.id, lowered))
                m_savedVolumes.insert(input.id, input.channelVolumes);
        }
        const auto tracked = m_savedVolumes.keys();
        for (int id : tracked) {
            if (!alive.contains(id))
                m_savedVolumes.remove(id);
        }
    }

    void scanMute() {
        const QVector<SinkInputInfo> inputs = listInputs();
        QSet<int> alive;
        for (const SinkInputInfo &input : inputs) {
            alive.insert(input.id);
            if (m_mutedStreams.contains(input.id))
                continue;
            if (!isEligibleBackgroundStream(input, static_cast<qint64>(::getpid())))
                continue;
            if (setStreamMute(input.id, true))
                m_mutedStreams.insert(input.id);
        }
        const auto tracked = m_mutedStreams.values();
        for (int id : tracked) {
            if (!alive.contains(id))
                m_mutedStreams.remove(id);
        }
    }

    void pausePlayingPlayers() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || !bus.interface())
            return;
        const QDBusReply<QStringList> services = bus.interface()->registeredServiceNames();
        if (!services.isValid())
            return;
        for (const QString &service : services.value()) {
            if (!service.startsWith(kMprisPrefix) || m_pausedPlayers.contains(service))
                continue;
            if (mprisPlaybackStatus(bus, service) != QLatin1String("Playing"))
                continue;
            if (mprisCall(bus, service, QStringLiteral("Pause")))
                m_pausedPlayers.append(service);
        }
    }

    void resumePausedPlayers() {
        if (m_pausedPlayers.isEmpty())
            return;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected() && bus.interface()) {
            for (const QString &service : std::as_const(m_pausedPlayers)) {
                if (mprisPlaybackStatus(bus, service) == QLatin1String("Paused"))
                    mprisCall(bus, service, QStringLiteral("Play"));
            }
        }
        m_pausedPlayers.clear();
    }

    void releaseTransient() {
        if (!m_savedVolumes.isEmpty()) {
            const auto saved = m_savedVolumes;
            m_savedVolumes.clear();
            for (auto it = saved.cbegin(); it != saved.cend(); ++it)
                setStreamVolume(it.key(), it.value());
        }
        if (!m_mutedStreams.isEmpty()) {
            const auto muted = m_mutedStreams.values();
            m_mutedStreams.clear();
            for (int id : muted)
                setStreamMute(id, false);
        }
        resumePausedPlayers();
    }

    QString m_configPath;
    QString m_controlPath;
    QString m_pluginPath;
    QString m_pactl;
    QString m_pipewire;
    QProcess *m_filter = nullptr;
    QHash<int, QString> m_origins;
    QHash<int, QVector<int>> m_savedVolumes;
    QSet<int> m_mutedStreams;
    QStringList m_pausedPlayers;
    QString m_defaultSink;
    PlaybackMode m_mode = PlaybackMode::KeepPlaying;
    bool m_active = false;
    bool m_routing = false;
    QElapsedTimer m_filterBackoffTimer;
    int m_filterBackoffMs = 0;
    bool m_warnedUnavailable = false;
    bool m_warnedMissingPlugin = false;
    bool m_warnedOtherMuffle = false;
};

QVector<SinkInputInfo> parseSinkInputs(const QByteArray &pactlOutput) {
    QVector<SinkInputInfo> result;
    SinkInputInfo current;
    bool haveInput = false;
    bool inProperties = false;
    static const QRegularExpression volumeRegex(QStringLiteral("(\\d+)\\s*/\\s*\\d+%"));

    const auto flush = [&] {
        if (haveInput)
            result.append(current);
        haveInput = false;
        inProperties = false;
        current = SinkInputInfo{};
    };

    for (const QString &rawLine : QString::fromUtf8(pactlOutput).split(QLatin1Char('\n'))) {
        const QString line = rawLine.trimmed();
        if (line.startsWith(QStringLiteral("Sink Input #"))) {
            flush();
            bool ok = false;
            const int id = line.mid(QStringLiteral("Sink Input #").size()).toInt(&ok);
            if (!ok)
                continue;
            haveInput = true;
            current.id = id;
            continue;
        }
        if (!haveInput)
            continue;
        if (line == QStringLiteral("Properties:")) {
            inProperties = true;
            continue;
        }
        if (!inProperties) {
            if (line.startsWith(QStringLiteral("Sink:"))) {
                current.sinkId = line.mid(QStringLiteral("Sink:").size()).trimmed().toInt();
            } else if (line.startsWith(QStringLiteral("Corked:"))) {
                current.corked = line.mid(QStringLiteral("Corked:").size()).trimmed()
                                 == QStringLiteral("yes");
            } else if (line.startsWith(QStringLiteral("Mute:"))) {
                current.mute = line.mid(QStringLiteral("Mute:").size()).trimmed()
                               == QStringLiteral("yes");
            } else if (line.startsWith(QStringLiteral("Volume:"))) {
                auto matches = volumeRegex.globalMatch(line);
                while (matches.hasNext())
                    current.channelVolumes.append(matches.next().captured(1).toInt());
            }
            continue;
        }
        if (line.isEmpty())
            continue;
        const int equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        const QString value = unquote(line.mid(equals + 1));
        if (!key.isEmpty())
            current.properties.insert(key, value);
    }
    flush();
    return result;
}

QHash<int, QString> parseSinkNames(const QByteArray &pactlShortOutput) {
    QHash<int, QString> names;
    for (const QString &line : QString::fromUtf8(pactlShortOutput).split(QLatin1Char('\n'))) {
        const QStringList fields = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() < 2)
            continue;
        bool ok = false;
        const int id = fields.at(0).toInt(&ok);
        if (ok)
            names.insert(id, fields.at(1));
    }
    return names;
}

bool isEligibleBackgroundStream(const SinkInputInfo &input, qint64 kiviPid) {
    if (input.corked || input.mute)
        return false;

    const QString nodeName = property(input, "node.name").toLower();
    const QString mediaName = property(input, "media.name").toLower();
    const QString appName = property(input, "application.name").toLower();
    const QString binary = property(input, "application.process.binary").toLower();
    const QString role = property(input, "media.role").toLower();
    const QString linkGroup = property(input, "node.link-group").toLower();
    const qint64 pid = property(input, "application.process.id").toLongLong();

    if (pid > 0 && kiviPid > 0 && pid == kiviPid)
        return false;
    if (nodeName == QStringLiteral("kivi") || mediaName == QStringLiteral("kivi")
        || appName == QStringLiteral("kivi") || binary == QStringLiteral("kivi")) {
        return false;
    }
    if (role == QStringLiteral("event") || role == QStringLiteral("notification"))
        return false;
    if (nodeName.contains(QStringLiteral("muffle")) || mediaName.contains(QStringLiteral("muffle"))
        || linkGroup.contains(QStringLiteral("muffle"))) {
        return false;
    }
    return !(nodeName.isEmpty() && mediaName.isEmpty() && appName.isEmpty());
}

PlaybackController::PlaybackController(QObject *parent) : QObject(parent) {
    const QString runtime = KiviPaths::runtimeDir();
    KiviPaths::ensureDir(runtime);
    m_controlPath = runtime + QStringLiteral("/muffle-control");
    writeControl(false);
    const QString configPath = runtime + QStringLiteral("/muffle-filter.conf");

    auto *worker = new PlaybackWorker(configPath, m_controlPath, pluginPath());
    m_worker = worker;
    m_thread = new QThread;
    worker->moveToThread(m_thread);
    m_thread->start();

    QMetaObject::invokeMethod(worker, [worker] { worker->startup(); }, Qt::QueuedConnection);

    m_pollTimer = new QTimer(this);
    m_pollTimer->setSingleShot(true);
    m_pollTimer->setInterval(Kivi::kTimings.audio.playbackPoll);
    connect(m_pollTimer, &QTimer::timeout, this, [this] {
        if (!m_worker || m_scanInFlight)
            return;
        m_scanInFlight = true;
        QPointer<PlaybackController> guard(this);
        QMetaObject::invokeMethod(m_worker, [guard, worker = m_worker] {
            worker->scan();
            if (!guard)
                return;
            QMetaObject::invokeMethod(guard.data(), [guard] {
                if (!guard)
                    return;
                guard->m_scanInFlight = false;
                guard->updatePolling();
            }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    });
}

PlaybackController::~PlaybackController() {
    if (m_pollTimer)
        m_pollTimer->stop();
    writeControl(false);
    if (m_thread && m_worker) {
        PlaybackWorker *worker = m_worker;
        QMetaObject::invokeMethod(worker, [worker] {
            worker->shutdown();
            delete worker;
        }, Qt::BlockingQueuedConnection);
        m_worker = nullptr;
        m_thread->quit();
        m_thread->wait();
    }
    delete m_thread;
    m_thread = nullptr;
}

void PlaybackController::setMode(PlaybackMode mode) {
    if (m_mode == mode)
        return;
    m_mode = mode;
    writeControl(m_mode == PlaybackMode::Muffle && m_dictating);
    updatePolling();
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker,
                                  [worker = m_worker, mode = m_mode, active = m_dictating] {
                                      worker->apply(mode, active);
                                  },
                                  Qt::QueuedConnection);
    }
}

void PlaybackController::setDictating(bool active) {
    if (m_dictating == active)
        return;
    m_dictating = active;
    writeControl(m_mode == PlaybackMode::Muffle && m_dictating);
    updatePolling();
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker,
                                  [worker = m_worker, mode = m_mode, active = m_dictating] {
                                      worker->apply(mode, active);
                                  },
                                  Qt::QueuedConnection);
    }
}

bool PlaybackController::pollingNeeded() const {
    return m_mode == PlaybackMode::Muffle
           || (m_dictating && m_mode != PlaybackMode::KeepPlaying);
}

void PlaybackController::updatePolling() {
    if (!m_pollTimer)
        return;
    if (!pollingNeeded()) {
        m_pollTimer->stop();
        return;
    }
    if (!m_scanInFlight && !m_pollTimer->isActive())
        m_pollTimer->start();
}

void PlaybackController::writeControl(bool active) {
    if (m_controlPath.isEmpty())
        return;
    KiviPaths::ensureDir(QFileInfo(m_controlPath).absolutePath());
    QSaveFile file(m_controlPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return;
    const char byte = active ? 1 : 0;
    if (file.write(&byte, 1) != 1)
        return;
    file.commit();
}

QString PlaybackController::pluginPath() {
    const QString override = qEnvironmentVariable("KIVI_MUFFLE_PLUGIN");
    if (!override.isEmpty() && QFileInfo::exists(override))
        return QFileInfo(override).absoluteFilePath();
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        appDir + QStringLiteral("/libkivi_muffle.so"),
        appDir + QStringLiteral("/../lib/kivi/libkivi_muffle.so"),
        appDir + QStringLiteral("/../lib64/kivi/libkivi_muffle.so"),
        appDir + QStringLiteral("/../lib/x86_64-linux-gnu/kivi/libkivi_muffle.so"),
        appDir + QStringLiteral("/../lib/aarch64-linux-gnu/kivi/libkivi_muffle.so"),
    };
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return QFileInfo(candidate).canonicalFilePath();
    }
    return {};
}

} // namespace Kivi
