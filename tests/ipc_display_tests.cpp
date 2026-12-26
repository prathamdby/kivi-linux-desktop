// The service moves to the caller's display, and a hold-to-talk release still lands.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "core/paths.h"
#include "ipc/client.h"
#include "ipc/oneshot.h"
#include "ipc/protocol.h"
#include "ipc/server.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

constexpr int kRetryMs = 80;
constexpr int kSettleMs = 40;
constexpr int kQuietMs = 200;

QJsonObject stateBody(const char *phase, bool otpSent = false, bool incognito = false) {
    return {{u"phase"_s, QString::fromLatin1(phase)},
            {u"retrying"_s, false},
            {u"busy"_s, false},
            {u"oauthPending"_s, false},
            {u"otpSent"_s, otpSent},
            {u"settings"_s, QJsonObject{{u"incognito"_s, incognito}}}};
}

int lineCount(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QStringList commandLog(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList commands;
    for (const QByteArray &line : file.readAll().split('\n')) {
        if (!line.isEmpty())
            commands.append(QString::fromUtf8(line));
    }
    return commands;
}

bool running(qint64 pid) {
    QFile file(u"/proc/%1/stat"_s.arg(pid));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray stat = file.readAll();
    return !stat.mid(stat.lastIndexOf(')') + 2).startsWith('Z');
}

void stopPid(qint64 pid) {
    if (pid <= 1 || pid == ::getpid() || !running(pid))
        return;
    ::kill(static_cast<pid_t>(pid), SIGTERM);
    QElapsedTimer timer;
    timer.start();
    while (running(pid) && timer.elapsed() < 2000)
        QTest::qWait(20);
}

class Home {
public:
    QTemporaryDir dir;
    ScopedEnv socket;
    QString path;
    QString ready;
    QString logFile;
    QString stateFile;
    QString starts;

    Home()
        : socket("KIVI_SOCKET_PATH", (dir.path() + u"/control.sock"_s).toUtf8()),
          path(dir.path() + u"/control.sock"_s),
          ready(dir.path() + u"/ready"_s),
          logFile(dir.path() + u"/commands"_s),
          stateFile(dir.path() + u"/state.json"_s),
          starts(dir.path() + u"/starts"_s) {}

    bool ok() const { return dir.isValid(); }

    bool writeState(const QJsonObject &state) const {
        return write(stateFile, QJsonDocument(state).toJson(QJsonDocument::Compact));
    }
};

// Restores every variable a display test sets, including ones a child inherits.
class Env {
public:
    Env(const char *name, const QByteArray &value) : m_guard(name, value) {}

private:
    ScopedEnv m_guard;
};

class ServiceEnv {
public:
    Env ready;
    Env logFile;
    Env stateFile;
    Env starts;
    Env version;

    explicit ServiceEnv(const Home &home, const QByteArray &serviceVersion = "0.2.0")
        : ready("KIVI_DISPLAY_READY", home.ready.toUtf8()),
          logFile("KIVI_DISPLAY_LOG", home.logFile.toUtf8()),
          stateFile("KIVI_DISPLAY_STATE", home.stateFile.toUtf8()),
          starts("KIVI_DISPLAY_STARTS", home.starts.toUtf8()),
          version("KIVI_DISPLAY_VERSION", serviceVersion) {}
};

class Peer {
public:
    QProcess process;
    QString exe;
    qint64 pid = 0;

    bool start(const Home &home, const QByteArray &wayland, const QByteArray &x11, bool namedKivi) {
        exe = namedKivi ? home.dir.filePath(u"kivi"_s) : QCoreApplication::applicationFilePath();
        if (namedKivi && !QFile::exists(exe)) {
            if (!QFile::copy(QCoreApplication::applicationFilePath(), exe))
                return false;
            if (!QFile::setPermissions(exe, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
                return false;
        }
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"KIVI_DISPLAY_SERVICE"_s, u"1"_s);
        if (wayland.isEmpty())
            env.remove(u"WAYLAND_DISPLAY"_s);
        else
            env.insert(u"WAYLAND_DISPLAY"_s, QString::fromUtf8(wayland));
        if (x11.isEmpty())
            env.remove(u"DISPLAY"_s);
        else
            env.insert(u"DISPLAY"_s, QString::fromUtf8(x11));
        process.setProcessEnvironment(env);
        process.setProgram(exe);
        process.setArguments({});
        process.start();
        QSignalSpy started(&process, &QProcess::started);
        if (!started.wait(2000) && process.state() == QProcess::NotRunning)
            return false;
        pid = process.processId();
        return waitReady(home);
    }

    bool waitReady(const Home &home) const {
        QElapsedTimer timer;
        timer.start();
        while (QFileInfo(home.ready).size() == 0) {
            if (timer.elapsed() >= 3000 || process.state() == QProcess::NotRunning)
                return false;
            QTest::qWait(20);
        }
        return true;
    }

    bool alive() const { return process.state() != QProcess::NotRunning; }

    bool waitDead(int ms = 3000) {
        if (!alive())
            return true;
        QSignalSpy finished(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
        return finished.wait(ms) || !alive();
    }

    void stop() {
        if (!alive())
            return;
        process.kill();
        QSignalSpy finished(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
        finished.wait(2000);
    }
};

class StartedPids {
public:
    QString path;
    explicit StartedPids(const QString &starts) : path(starts) {}
    ~StartedPids() {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return;
        for (const QByteArray &line : file.readAll().split('\n'))
            stopPid(line.trimmed().toLongLong());
    }
};

int g_termPipe[2] = {-1, -1};

void termHandler(int) {
    const char byte = 1;
    if (g_termPipe[1] >= 0)
        (void)::write(g_termPipe[1], &byte, 1);
}

void noteStart() {
    const QByteArray path = qgetenv("KIVI_DISPLAY_STARTS");
    if (path.isEmpty())
        return;
    const int fd = ::open(path.constData(), O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0)
        return;
    char line[64];
    const int n = ::snprintf(line, sizeof(line), "%lld\n", static_cast<long long>(::getpid()));
    if (n > 0)
        (void)::write(fd, line, static_cast<size_t>(n));
    ::close(fd);
}

int runDisplayService() {
    int argc = 1;
    char name[] = "kivi";
    char *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    app.setApplicationVersion(qEnvironmentVariable("KIVI_DISPLAY_VERSION", "0.2.0"));

    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_termPipe) == 0) {
        auto *notifier = new QSocketNotifier(g_termPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
        struct sigaction action {};
        action.sa_handler = termHandler;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        ::sigaction(SIGTERM, &action, nullptr);
    }

    const QString statePath = qEnvironmentVariable("KIVI_DISPLAY_STATE");
    const QString logPath = qEnvironmentVariable("KIVI_DISPLAY_LOG");
    QJsonObject state = stateBody("idle");
    const auto readState = [&] {
        QFile file(statePath);
        if (!file.open(QIODevice::ReadOnly))
            return;
        const QJsonObject next = QJsonDocument::fromJson(file.readAll()).object();
        if (!next.isEmpty())
            state = next;
    };
    readState();
    const auto logCommand = [&](const QString &command) {
        QFile file(logPath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Append))
            file.write(command.toUtf8() + '\n');
    };

    kivi::ipc::Server server;
    const auto answer = [&](const QString &command) {
        server.on(command, kivi::ipc::Access::Control, [&, command](const QJsonObject &, Reply reply) {
            readState();
            logCommand(command);
            reply(true, state, {});
        });
    };
    for (const char *command : {"status", "start", "stop", "toggle", "cancel", "edit_start", "edit_stop", "edit_toggle",
                                "edit_cancel", "clipboard_record"})
        answer(QString::fromLatin1(command));
    server.topic(u"state"_s, [&] { return QJsonObject{{u"state"_s, state}}; });
    QObject::connect(&server, &kivi::ipc::Server::shutdownRequested, &app, [&] {
        logCommand(u"shutdown"_s);
        QCoreApplication::quit();
    });

    const QString socketPath = KiviPaths::socketPath();
    QDir().mkpath(QFileInfo(socketPath).path());
    if (!server.listen(socketPath))
        return 2;
    noteStart();
    const QByteArray readyPath = qgetenv("KIVI_DISPLAY_READY");
    if (!readyPath.isEmpty()) {
        const int fd = ::open(readyPath.constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd >= 0) {
            char line[64];
            const int n = ::snprintf(line, sizeof(line), "%lld\n", static_cast<long long>(::getpid()));
            if (n > 0)
                (void)::write(fd, line, static_cast<size_t>(n));
            ::close(fd);
        }
    }

    QTimer refresh;
    QObject::connect(&refresh, &QTimer::timeout, &app, [&] {
        const QJsonObject before = state;
        readState();
        if (state != before)
            server.publish(u"state"_s);
    });
    refresh.start(30);
    QTimer::singleShot(20000, &app, &QCoreApplication::quit);
    return app.exec();
}

bool stayedUp(Peer &peer) {
    if (!peer.alive())
        return false;
    QSignalSpy finished(&peer.process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
    return !finished.wait(kQuietMs) && peer.alive();
}

// `hello` is answered inside the server and never reaches the command log.
bool sawState(kivi::ipc::Client &client) {
    QSignalSpy events(&client, &kivi::ipc::Client::event);
    client.connectToService();
    QElapsedTimer timer;
    timer.start();
    while (events.count() == 0 && timer.elapsed() < 3000)
        QTest::qWait(20);
    return events.count() > 0;
}

} // namespace

class DisplayTests : public QObject {
    Q_OBJECT

private slots:
    void headlessCallerDoesNotRestartTheService();
    void commandLineRestartsWhenTheWaylandDisplayDiffers();
    void commandLineRestartsWhenTheXDisplayDiffers();
    void commandLineRestartsWhenOnlyTheXDisplayDiffers();
    void matchingDisplayDoesNotRestartTheService();
    void versionDifferenceDoesNotRestartTheCommandLine();
    void stopAfterTheDisplayChangedReachesTheService();
    void holdToTalkReleaseSurvivesADisplayChange();
    void commandLineDoesNotRestartWhileAnEmailCodeIsPending();
    void windowRestartsAnIdleServiceOnAnotherDisplay();
    void windowRestartsOnceTheTakeEndsOnTheWrongDisplay();
    void windowWithoutADisplayDoesNotRestart();
    void windowDoesNotReplaceANewerServiceForDisplay();
    void pillDoesNotRestartForDisplay();
    void newerWindowKeepsAServiceWaitingForAnEmailCode();
    void newerWindowReplacesWhenTheEmailCodeWaitEnds();
};

void DisplayTests::headlessCallerDoesNotRestartTheService() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env noWayland("WAYLAND_DISPLAY", "");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY(kivi::ipc::ensureService(&error));
    QVERIFY2(stayedUp(peer), "a caller with no display must not replace the service");
    QCOMPARE(lineCount(home.starts), 1);
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    peer.stop();
}

void DisplayTests::commandLineRestartsWhenTheWaylandDisplayDiffers() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
    QVERIFY(peer.waitDead());
    QCOMPARE(lineCount(home.starts), 2);
    bool ok = false;
    const QJsonObject reply = kivi::ipc::requestSync(u"start"_s, {}, &ok, 1000);
    QVERIFY(ok);
    QVERIFY(commandLog(home.logFile).contains(u"start"_s));
}

void DisplayTests::commandLineRestartsWhenTheXDisplayDiffers() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env noWayland("WAYLAND_DISPLAY", "");
    Env x11("DISPLAY", ":2");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "", ":1", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
    QVERIFY(peer.waitDead());
    QCOMPARE(lineCount(home.starts), 2);
}

void DisplayTests::commandLineRestartsWhenOnlyTheXDisplayDiffers() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-1");
    Env x11("DISPLAY", ":2");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":1", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
    QVERIFY(peer.waitDead());
    QCOMPARE(lineCount(home.starts), 2);
}

void DisplayTests::matchingDisplayDoesNotRestartTheService() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-1");
    Env x11("DISPLAY", ":0");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY(kivi::ipc::ensureService(&error));
    QVERIFY(stayedUp(peer));
    QCOMPARE(lineCount(home.starts), 1);
    peer.stop();
}

void DisplayTests::versionDifferenceDoesNotRestartTheCommandLine() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home, "0.1.0");
    Env wayland("WAYLAND_DISPLAY", "wayland-1");
    Env x11("DISPLAY", ":0");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY(kivi::ipc::ensureService(&error));
    bool ok = false;
    const QJsonObject reply = kivi::ipc::requestSync(u"stop"_s, {}, &ok, 1000);
    QVERIFY(ok);
    QVERIFY(stayedUp(peer));
    const QStringList log = commandLog(home.logFile);
    QCOMPARE(log.filter(u"hello"_s), QStringList());
    QCOMPARE(log.filter(u"shutdown"_s), QStringList());
    QVERIFY(log.contains(u"stop"_s));
    peer.stop();
}

void DisplayTests::stopAfterTheDisplayChangedReachesTheService() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("listening")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", true), qPrintable(peer.process.errorString()));

    bool ok = false;
    const QJsonObject reply = kivi::ipc::requestSync(u"stop"_s, {}, &ok, 1000);
    QVERIFY(ok);
    QVERIFY(stayedUp(peer));
    QCOMPARE(lineCount(home.starts), 1);
    QVERIFY(commandLog(home.logFile).contains(u"stop"_s));
    peer.stop();
}

void DisplayTests::holdToTalkReleaseSurvivesADisplayChange() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("listening")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", true), qPrintable(peer.process.errorString()));

    bool ok = false;
    QVERIFY(kivi::ipc::requestSync(u"stop"_s, {}, &ok, 1000).value(u"ok"_s).toBool());
    QVERIFY(peer.alive());
    QVERIFY(commandLog(home.logFile).contains(u"stop"_s));

    QString error;
    QVERIFY(kivi::ipc::ensureService(&error));
    QVERIFY2(stayedUp(peer), "a recording service is not replaced, so the release already sent still had a target");
    QCOMPARE(lineCount(home.starts), 1);

    QVERIFY(home.writeState(stateBody("idle")));
    QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
    QVERIFY(peer.waitDead());
    QCOMPARE(lineCount(home.starts), 2);
}

void DisplayTests::commandLineDoesNotRestartWhileAnEmailCodeIsPending() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle", true)));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", true), qPrintable(peer.process.errorString()));

    QString error;
    QVERIFY(kivi::ipc::ensureService(&error));
    QVERIFY2(stayedUp(peer), "replacing the service would drop the emailed code");
    QCOMPARE(lineCount(home.starts), 1);
    peer.stop();
}

void DisplayTests::windowRestartsAnIdleServiceOnAnotherDisplay() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle", false, true)));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", false), qPrintable(peer.process.errorString()));

    std::unique_ptr<kivi::ipc::Server> replacement;
    QJsonObject settings;
    int starts = 0;
    kivi::ipc::Client client;
    client.keepServiceRunning(
        [&] {
            ++starts;
            replacement = std::make_unique<kivi::ipc::Server>();
            replacement->on(u"settings_set"_s, kivi::ipc::Access::App,
                            [&](const QJsonObject &request, Reply reply) {
                                settings = request;
                                reply(true, {}, {});
                            });
            return replacement->listen(home.path);
        },
        kRetryMs, kSettleMs);
    client.connectToService();
    QVERIFY(peer.waitDead());
    QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 3000);
    QCOMPARE(starts, 1);
    QTRY_VERIFY_WITH_TIMEOUT(!settings.isEmpty(), 1000);
    QCOMPARE(settings.value(u"settings"_s).toObject().value(u"incognito"_s).toBool(), true);
    QVERIFY(commandLog(home.logFile).contains(u"shutdown"_s));
}

void DisplayTests::windowRestartsOnceTheTakeEndsOnTheWrongDisplay() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("listening")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client client;
    client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    QVERIFY(sawState(client));
    QVERIFY(stayedUp(peer));
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    QCOMPARE(starts, 0);

    QVERIFY(home.writeState(stateBody("idle")));
    QVERIFY(peer.waitDead(3000));
    QTRY_COMPARE_WITH_TIMEOUT(starts, 1, 3000);
}

void DisplayTests::windowWithoutADisplayDoesNotRestart() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env noWayland("WAYLAND_DISPLAY", "");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client client;
    client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    client.connectToService();
    QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 3000);
    QVERIFY(stayedUp(peer));
    QCOMPARE(starts, 0);
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    peer.stop();
}

void DisplayTests::windowDoesNotReplaceANewerServiceForDisplay() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home, "9.0.0");
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client client;
    QSignalSpy newer(&client, &kivi::ipc::Client::serviceIsNewer);
    client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    client.connectToService();
    QTRY_VERIFY_WITH_TIMEOUT(client.outdated(), 3000);
    QCOMPARE(newer.count(), 1);
    QVERIFY(stayedUp(peer));
    QCOMPARE(starts, 0);
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    peer.stop();
}

void DisplayTests::pillDoesNotRestartForDisplay() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle")));
    ServiceEnv files(home);
    Env wayland("WAYLAND_DISPLAY", "wayland-new");
    Env noX("DISPLAY", "");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-old", "", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client pill(u"pill"_s);
    pill.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    pill.connectToService();
    QTRY_VERIFY_WITH_TIMEOUT(pill.connected(), 3000);
    QVERIFY(stayedUp(peer));
    QCOMPARE(starts, 0);
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    peer.stop();
}

void DisplayTests::newerWindowKeepsAServiceWaitingForAnEmailCode() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle", true)));
    ServiceEnv files(home, "0.1.0");
    Env wayland("WAYLAND_DISPLAY", "wayland-1");
    Env x11("DISPLAY", ":0");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client client;
    client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    QVERIFY(sawState(client));
    QVERIFY2(stayedUp(peer), "the emailed code lives only in the service that sent it");
    QCOMPARE(commandLog(home.logFile).filter(u"shutdown"_s), QStringList());
    QCOMPARE(starts, 0);
    peer.stop();
}

void DisplayTests::newerWindowReplacesWhenTheEmailCodeWaitEnds() {
    Home home;
    QVERIFY(home.ok());
    QVERIFY(home.writeState(stateBody("idle", true)));
    ServiceEnv files(home, "0.1.0");
    Env wayland("WAYLAND_DISPLAY", "wayland-1");
    Env x11("DISPLAY", ":0");
    StartedPids started(home.starts);
    Peer peer;
    QVERIFY2(peer.start(home, "wayland-1", ":0", false), qPrintable(peer.process.errorString()));

    int starts = 0;
    kivi::ipc::Client client;
    client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
    QVERIFY(sawState(client));
    QVERIFY(stayedUp(peer));

    QVERIFY(home.writeState(stateBody("idle")));
    QVERIFY(peer.waitDead(3000));
    QTRY_COMPARE_WITH_TIMEOUT(starts, 1, 3000);
}

int main(int argc, char **argv) {
    if ((argc > 1 && qstrcmp(argv[1], "--daemon") == 0) || qEnvironmentVariableIsSet("KIVI_DISPLAY_SERVICE"))
        return runDisplayService();
    QCoreApplication app(argc, argv);
    app.setApplicationVersion(u"0.2.0"_s);
    DisplayTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "ipc_display_tests.moc"
