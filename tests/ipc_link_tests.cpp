// Protocol 2 between the window and the service.

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "core/paths.h"
#include "core/timings.h"
#include "core/types.h"
#include "ipc/client.h"
#include "ipc/oneshot.h"
#include "ipc/protocol.h"
#include "ipc/server.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace support;

extern char **environ;

class RequestBell : public QObject {
    Q_OBJECT
public:
    void ring() { emit arrived(); }
signals:
    void arrived();
};

namespace {

const QString kUpdated = u"Kivi was updated. Close this window and open it again."_s;
const QString kNotRunning = u"Kivi is not running."_s;

constexpr int kRetryMs = 40;
constexpr int kSettleMs = 40;
constexpr int kQuietMs = kSettleMs * 2;

QJsonObject stateBody(const char *phase, bool retrying = false, bool busy = false, bool oauth = false,
                      bool incognito = false) {
    return {{u"phase"_s, QString::fromLatin1(phase)},
            {u"retrying"_s, retrying},
            {u"busy"_s, busy},
            {u"oauthPending"_s, oauth},
            {u"settings"_s, QJsonObject{{u"incognito"_s, incognito}}}};
}

QStringList keysOf(const QJsonObject &object) {
    QStringList keys = object.keys();
    keys.sort();
    return keys;
}

class Home {
public:
    QTemporaryDir dir;
    ScopedEnv socket;
    QString path;

    Home()
        : socket("KIVI_SOCKET_PATH", (dir.path() + u"/control.sock"_s).toUtf8()),
          path(dir.path() + u"/control.sock"_s) {}

    bool ok() const { return dir.isValid(); }
};

class Pipe {
public:
    QLocalSocket socket;
    QByteArray buffer;
    QList<QJsonObject> lines;

    bool open(const QString &path) {
        socket.connectToServer(path);
        if (socket.state() == QLocalSocket::ConnectedState)
            return true;
        QSignalSpy connected(&socket, &QLocalSocket::connected);
        return connected.wait(1000);
    }

    void send(const QJsonObject &object) { kivi::ipc::writeLine(socket, object); }

    int absorb() {
        buffer.append(socket.readAll());
        lines += kivi::ipc::takeLines(buffer);
        return lines.size();
    }

    bool waitFor(int count, int ms = 1000) {
        QSignalSpy ready(&socket, &QLocalSocket::readyRead);
        QElapsedTimer timer;
        timer.start();
        while (absorb() < count && timer.elapsed() < ms) {
            const int left = ms - int(timer.elapsed());
            if (left <= 0)
                break;
            ready.wait(left);
        }
        return absorb() >= count;
    }
};

bool stayedQuiet(Pipe &pipe) {
    pipe.absorb();
    const int before = pipe.lines.size();
    QSignalSpy ready(&pipe.socket, &QLocalSocket::readyRead);
    ready.wait(kQuietMs);
    pipe.absorb();
    return pipe.lines.size() == before;
}

class Scripted {
public:
    QLocalServer server;
    RequestBell bell;
    QList<QPointer<QLocalSocket>> clients;
    QList<QJsonObject> requests;
    QHash<QLocalSocket *, QByteArray> buffers;
    int protocol = 2;
    QString version = u"0.2.0"_s;
    bool knownHello = true;
    bool closeOnShutdown = false;
    QJsonObject state;
    bool pushState = false;

    bool listen(const QString &path) {
        QLocalServer::removeServer(path);
        if (!server.listen(path))
            return false;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] { accept(); });
        return true;
    }

    void setState(const QJsonObject &body) {
        state = body;
        pushState = true;
        const QJsonObject event{{u"event"_s, u"state"_s}, {u"state"_s, body}};
        for (const QPointer<QLocalSocket> &socket : clients) {
            if (socket)
                kivi::ipc::writeLine(*socket, event);
        }
    }

    void accept() {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            clients.append(socket);
            if (pushState)
                kivi::ipc::writeLine(*socket, QJsonObject{{u"event"_s, u"state"_s}, {u"state"_s, state}});
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [this, socket] { read(socket); });
            QObject::connect(socket, &QLocalSocket::disconnected, socket, [socket] { socket->deleteLater(); });
        }
    }

    void read(QLocalSocket *socket) {
        QByteArray &buffer = buffers[socket];
        buffer.append(socket->readAll());
        const QList<QJsonObject> lines = kivi::ipc::takeLines(buffer);
        for (const QJsonObject &request : lines) {
            bell.ring();
            requests.append(request);
            const QString command = request.value(u"command"_s).toString();
            if (command == u"hello"_s) {
                QJsonObject reply{{u"id"_s, request.value(u"id"_s)}};
                if (knownHello) {
                    reply.insert(u"ok"_s, true);
                    reply.insert(u"result"_s, QJsonObject{{u"protocol"_s, protocol}, {u"version"_s, version}});
                } else {
                    reply.insert(u"ok"_s, false);
                    reply.insert(u"error"_s, u"Unknown command: hello"_s);
                }
                kivi::ipc::writeLine(*socket, reply);
            } else if (command == u"shutdown"_s && closeOnShutdown) {
                kivi::ipc::writeLine(*socket, QJsonObject{{u"id"_s, request.value(u"id"_s)}, {u"ok"_s, true}});
                const QString name = server.fullServerName();
                server.close();
                QLocalServer::removeServer(name);
                for (const QPointer<QLocalSocket> &client : clients) {
                    if (client)
                        client->abort();
                }
            } else {
                kivi::ipc::writeLine(*socket,
                                     QJsonObject{{u"id"_s, request.value(u"id"_s)},
                                                 {u"ok"_s, true},
                                                 {u"result"_s, QJsonObject{}}});
            }
        }
    }

    int count(const QString &command) const {
        int n = 0;
        for (const QJsonObject &request : requests) {
            if (request.value(u"command"_s).toString() == command)
                ++n;
        }
        return n;
    }
};

bool stayedWithoutShutdown(Scripted &scripted) {
    const int before = scripted.count(u"shutdown"_s);
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < kQuietMs) {
        QSignalSpy arrived(&scripted.bell, &RequestBell::arrived);
        const int left = kQuietMs - int(timer.elapsed());
        if (left <= 0)
            break;
        arrived.wait(left);
        if (scripted.count(u"shutdown"_s) != before)
            return false;
    }
    return scripted.count(u"shutdown"_s) == before;
}

struct Started {
    QTemporaryDir dir;
    QProcess process;
    QString exe;
    QString ready;
    QString stateFile;
    QString sawHello;
    QString termCount;

    bool start(const QString &name, const QJsonObject &initial, bool countTerm) {
        if (!dir.isValid())
            return false;
        exe = dir.filePath(name);
        if (!QFile::copy(QCoreApplication::applicationFilePath(), exe))
            return false;
        if (!QFile::setPermissions(exe, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return false;
        ready = dir.filePath(u"ready"_s);
        stateFile = dir.filePath(u"state.json"_s);
        sawHello = dir.filePath(u"saw-hello"_s);
        termCount = dir.filePath(u"terms"_s);
        if (!write(stateFile, QJsonDocument(initial).toJson(QJsonDocument::Compact)))
            return false;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"KIVI_FAKE_OLD_SERVICE"_s, u"1"_s);
        env.insert(u"KIVI_SOCKET_PATH"_s, qEnvironmentVariable("KIVI_SOCKET_PATH"));
        env.insert(u"KIVI_FAKE_READY"_s, ready);
        env.insert(u"KIVI_FAKE_STATE"_s, stateFile);
        env.insert(u"KIVI_FAKE_SAW_HELLO"_s, sawHello);
        env.insert(u"KIVI_FAKE_TERM_COUNT"_s, termCount);
        if (countTerm)
            env.insert(u"KIVI_FAKE_COUNT_TERM"_s, u"1"_s);
        process.setProcessEnvironment(env);
        process.start(exe, {});
        QSignalSpy startedSpy(&process, &QProcess::started);
        if (!startedSpy.wait(2000) && process.state() == QProcess::NotRunning)
            return false;
        QElapsedTimer readyTimer;
        readyTimer.start();
        while (QFileInfo(ready).size() == 0) {
            if (readyTimer.elapsed() >= 3000)
                return false;
            QTimer tick;
            tick.setSingleShot(true);
            QSignalSpy waited(&tick, &QTimer::timeout);
            tick.start(20);
            waited.wait(50);
        }
        return true;
    }

    bool setState(const QJsonObject &body) {
        return write(stateFile, QJsonDocument(body).toJson(QJsonDocument::Compact));
    }

    bool alive() const { return process.state() != QProcess::NotRunning; }

    int terms() const {
        QFile file(termCount);
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : 0;
    }

    void stop() {
        if (process.state() == QProcess::NotRunning)
            return;
        process.kill();
        QSignalSpy finished(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
        finished.wait(2000);
    }
};

bool stayedUp(QProcess &process) {
    if (process.state() == QProcess::NotRunning)
        return false;
    QSignalSpy finished(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
    return !finished.wait(kQuietMs) && process.state() != QProcess::NotRunning;
}

qint64 pidFrom(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toLongLong() : 0;
}

// An exited process nobody has reaped yet still has a /proc entry.
bool running(qint64 pid) {
    QFile file(u"/proc/%1/stat"_s.arg(pid));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray stat = file.readAll();
    return !stat.mid(stat.lastIndexOf(')') + 2).startsWith('Z');
}

void stopPid(const QString &path) {
    const qint64 pid = pidFrom(path);
    if (pid <= 1)
        return;
    ::kill(static_cast<pid_t>(pid), SIGTERM);
    QTRY_VERIFY_WITH_TIMEOUT(!running(pid), 2000);
}

std::unique_ptr<kivi::ipc::Server> listening(const QString &path) {
    auto server = std::make_unique<kivi::ipc::Server>();
    if (!server->listen(path))
        return nullptr;
    return server;
}

void registerControl(kivi::ipc::Server &server, QStringList *seen) {
    const QStringList commands{u"status"_s,      u"start"_s,       u"stop"_s,    u"toggle"_s,     u"cancel"_s,
                               u"edit_start"_s, u"edit_toggle"_s, u"edit_stop"_s, u"edit_cancel"_s,
                               u"clipboard_record"_s};
    for (const QString &command : commands) {
        server.on(command, kivi::ipc::Access::Control, [seen, command](const QJsonObject &, Reply reply) {
            if (seen)
                seen->append(command);
            reply(true, QJsonObject{{u"phase"_s, u"idle"_s}}, {});
        });
    }
}

int runDaemon() {
    if (const char *path = ::getenv("KIVI_DAEMON_PIDFILE")) {
        const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd >= 0) {
            char pid[32];
            const int n = ::snprintf(pid, sizeof(pid), "%lld", static_cast<long long>(::getpid()));
            if (n > 0)
                (void)::write(fd, pid, static_cast<size_t>(n));
            ::close(fd);
        }
    }
    int argc = 1;
    char name[] = "kivi";
    char *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    QLocalServer server;
    if (::getenv("KIVI_DAEMON_LISTEN")) {
        const QString path = KiviPaths::socketPath();
        QDir().mkpath(QFileInfo(path).path());
        QLocalServer::removeServer(path);
        if (!server.listen(path))
            return 2;
    }
    QTimer::singleShot(20000, &app, &QCoreApplication::quit);
    return app.exec();
}

int launchService(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const bool started = kivi::ipc::startService();
    const char *line = started ? "started\n" : "failed\n";
    const ssize_t wrote = ::write(STDOUT_FILENO, line, ::strlen(line));
    if (!started) {
        const char *err = "startService returned false\n";
        (void)::write(STDERR_FILENO, err, ::strlen(err));
    }
    return started && wrote > 0 ? 0 : 1;
}

int holdLock(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QLockFile lock(qEnvironmentVariable("KIVI_LOCK_PATH"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return 2;
    ::kill(::getpid(), SIGKILL);
    return 3;
}

volatile sig_atomic_t g_terms = 0;

void countTerm(int) { g_terms = g_terms + 1; }

int runFakeOldService(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIntValue("KIVI_FAKE_COUNT_TERM") == 1) {
        struct sigaction action {};
        action.sa_handler = countTerm;
        sigemptyset(&action.sa_mask);
        ::sigaction(SIGTERM, &action, nullptr);
    }
    const QString path = KiviPaths::socketPath();
    QDir().mkpath(QFileInfo(path).path());
    QLocalServer::removeServer(path);
    QLocalServer server;
    if (!server.listen(path))
        return 2;
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);

    QHash<QLocalSocket *, QByteArray> buffers;
    QList<QPointer<QLocalSocket>> clients;
    QByteArray lastState;
    const auto broadcast = [&](const QByteArray &body) {
        const QJsonObject event{{u"event"_s, u"state"_s}, {u"state"_s, QJsonDocument::fromJson(body).object()}};
        for (const QPointer<QLocalSocket> &socket : clients) {
            if (socket)
                kivi::ipc::writeLine(*socket, event);
        }
    };
    const auto pushCurrent = [&](QLocalSocket *socket) {
        if (lastState.isEmpty())
            return;
        kivi::ipc::writeLine(*socket, QJsonObject{{u"event"_s, u"state"_s},
                                                  {u"state"_s, QJsonDocument::fromJson(lastState).object()}});
    };
    QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            clients.append(socket);
            pushCurrent(socket);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                QByteArray &buffer = buffers[socket];
                buffer.append(socket->readAll());
                const QList<QJsonObject> lines = kivi::ipc::takeLines(buffer);
                for (const QJsonObject &request : lines) {
                    const QString command = request.value(u"command"_s).toString();
                    QJsonObject reply{{u"id"_s, request.value(u"id"_s)},
                                      {u"ok"_s, true},
                                      {u"result"_s, QJsonObject{}}};
                    if (command == u"hello"_s) {
                        reply.insert(u"ok"_s, false);
                        reply.remove(u"result"_s);
                        reply.insert(u"error"_s, u"Unknown command: hello"_s);
                        write(qEnvironmentVariable("KIVI_FAKE_SAW_HELLO"), "seen");
                    }
                    kivi::ipc::writeLine(*socket, reply);
                }
            });
        }
    });

    const QString statePath = qEnvironmentVariable("KIVI_FAKE_STATE");
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &app, [&] {
        QFile file(statePath);
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray now = file.readAll();
            if (!now.isEmpty() && now != lastState) {
                lastState = now;
                broadcast(now);
            }
        }
        if (qEnvironmentVariableIntValue("KIVI_FAKE_COUNT_TERM") == 1) {
            QFile count(qEnvironmentVariable("KIVI_FAKE_TERM_COUNT"));
            if (count.open(QIODevice::WriteOnly | QIODevice::Truncate))
                count.write(QByteArray::number(int(g_terms)));
        }
    });
    poll.start(20);
    write(qEnvironmentVariable("KIVI_FAKE_READY"), "ready");
    QTimer::singleShot(20000, &app, &QCoreApplication::quit);
    return app.exec();
}

void expectSignalled(QProcess &process) {
    QSignalSpy finished(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished));
    QVERIFY(finished.wait(2000) || process.state() == QProcess::NotRunning);
    QCOMPARE(process.exitStatus(), QProcess::CrashExit);
    QCOMPARE(process.exitCode(), int(SIGTERM));
}

} // namespace

class IpcLinkTests : public QObject {
    Q_OBJECT

private slots:
    void shownErrorUsesSourceAndArgs() {
        QCOMPARE(kivi::ipc::shownError(QJsonObject{{u"error"_s, u"plain"_s}}), u"plain"_s);
        const QJsonObject translated{{u"error"_s, u"ENGLISH"_s},
                                     {u"errorSource"_s, u"Saved %1 and %2."_s},
                                     {u"errorArgs"_s, QJsonArray{u"a"_s, u"b"_s}}};
        QCOMPARE(kivi::ipc::shownError(translated), u"Saved a and b."_s);
        QCOMPARE(kivi::ipc::updatedMessage().english(), kUpdated);
    }

    void insertErrorKeepsEnglishBesideSource() {
        QJsonObject object;
        kivi::ipc::insertError(object, Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {u"room"_s}, {}}, true);
        QCOMPARE(object.value(u"error"_s).toString(), u"Could not hear room."_s);
        QCOMPARE(object.value(u"errorSource"_s).toString(), u"Could not hear %1."_s);
        QCOMPARE(object.value(u"errorArgs"_s).toArray().first().toString(), u"room"_s);

        QJsonObject raw;
        kivi::ipc::insertError(raw, Message::text(u"server said no"_s), true);
        QCOMPARE(raw.value(u"error"_s).toString(), u"server said no"_s);
        QVERIFY(!raw.contains(u"errorSource"_s));

        QJsonObject hidden;
        kivi::ipc::insertError(hidden, Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {u"room"_s}, {}},
                               false);
        QVERIFY(!hidden.contains(u"errorSource"_s));
        QCOMPARE(hidden.value(u"error"_s).toString(), u"Could not hear room."_s);
    }

    void linesAreOneObjectEach() {
        QByteArray buffer = "not json\n{\"a\":1}\n{\"b\":";
        QList<QJsonObject> lines = kivi::ipc::takeLines(buffer);
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.at(0).value(u"a"_s).toInt(), 1);
        QCOMPARE(buffer, QByteArray("{\"b\":"));
        buffer += "2}\n\n";
        lines = kivi::ipc::takeLines(buffer);
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.at(0).value(u"b"_s).toInt(), 2);
        QVERIFY(buffer.isEmpty());
    }

    void lockFileKeepsTheSocketWithItsOwner() {
        Home home;
        QVERIFY(home.ok());
        auto first = std::make_unique<kivi::ipc::Server>();
        QVERIFY(first->listen(home.path));
        QVERIFY(QFile::exists(home.path + u".lock"_s));
        const QFileDevice::Permissions mode = QFile::permissions(home.path);
        QVERIFY((mode & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)) == 0);
        QVERIFY(mode & QFile::ReadOwner);
        QVERIFY(mode & QFile::WriteOwner);

        // The socket probe cannot see a service that has not bound yet.
        QVERIFY(QFile::remove(home.path));
        kivi::ipc::Server second;
        QVERIFY(!second.listen(home.path));
        first.reset();
        QVERIFY(second.listen(home.path));
    }

    void deadOwnerLockCanBeTaken() {
        Home home;
        QVERIFY(home.ok());
        QProcess holder;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"KIVI_LOCK_PATH"_s, home.path + u".lock"_s);
        holder.setProcessEnvironment(env);
        holder.start(QCoreApplication::applicationFilePath(), {u"--hold-lock"_s});
        QSignalSpy started(&holder, &QProcess::started);
        QVERIFY(started.wait(2000) || holder.state() != QProcess::NotRunning);
        QTRY_VERIFY_WITH_TIMEOUT(holder.state() == QProcess::NotRunning, 2000);
        kivi::ipc::Server server;
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
    }

    void liveSocketIsNotStolen() {
        Home home;
        QVERIFY(home.ok());
        QLocalServer occupant;
        QVERIFY(occupant.listen(home.path));
        kivi::ipc::Server server;
        QVERIFY(!server.listen(home.path));
        QVERIFY(QFile::exists(home.path));
        QLocalSocket probe;
        probe.connectToServer(home.path);
        QSignalSpy connected(&probe, &QLocalSocket::connected);
        QVERIFY(probe.state() == QLocalSocket::ConnectedState || connected.wait(500));
    }

    void staleSocketIsReplaced() {
        Home home;
        QVERIFY(home.ok());
        QLocalServer leftover;
        QVERIFY(leftover.listen(home.path));
        leftover.close();
        kivi::ipc::Server server;
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
    }

    void controlCommandsNeedNoHandshake() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QStringList seen;
        registerControl(server, &seen);
        QVERIFY(server.listen(home.path));

        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        const QStringList commands{u"status"_s,     u"start"_s,      u"stop"_s,           u"toggle"_s,
                                   u"cancel"_s,     u"edit_start"_s, u"edit_toggle"_s,    u"edit_stop"_s,
                                   u"edit_cancel"_s, u"clipboard_record"_s};
        for (const QString &command : commands)
            pipe.send(QJsonObject{{u"id"_s, 7}, {u"command"_s, command}});
        QVERIFY(pipe.waitFor(10));
        for (int i = 0; i < 10; ++i) {
            QCOMPARE(pipe.lines.at(i).value(u"id"_s).toInt(), 7);
            QVERIFY(pipe.lines.at(i).value(u"ok"_s).toBool());
            QVERIFY(!pipe.lines.at(i).contains(u"errorSource"_s));
            QVERIFY(!pipe.lines.at(i).contains(u"event"_s));
        }
        QCOMPARE(seen.size(), 10);
    }

    void appCommandNeedsHello() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.command(u"memory_get"_s, [](const QJsonObject &, Reply reply) { reply(true, {}, {}); });
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 8}, {u"command"_s, u"memory_get"_s}});
        QVERIFY(pipe.waitFor(1));
        QVERIFY(!pipe.lines.at(0).value(u"ok"_s).toBool());
        QCOMPARE(pipe.lines.at(0).value(u"error"_s).toString(), kUpdated);
        QCOMPARE(pipe.lines.at(0).value(u"id"_s).toInt(), 8);
    }

    void ungreetedConnectionGetsNothing() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.topic(u"state"_s, [] { return QJsonObject{{u"n"_s, 1}}; });
        QVERIFY(server.listen(home.path));
        Pipe quiet;
        QVERIFY(quiet.open(home.path));
        QVERIFY(stayedQuiet(quiet));
        QCOMPARE(quiet.lines.size(), 0);
    }

    void helloThenSnapshotsInOrder() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        const QStringList scrambled{u"usage"_s,  u"level"_s,    u"state"_s,   u"history"_s, u"desktop"_s,
                                    u"shortcuts"_s, u"clipboard"_s, u"memory"_s, u"privacy"_s, u"styles"_s};
        for (const QString &topic : scrambled)
            server.topic(topic, [topic] { return QJsonObject{{u"topic"_s, topic}}; });
        QVERIFY(server.listen(home.path));

        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 1},
                              {u"command"_s, u"hello"_s},
                              {u"protocol"_s, 1},
                              {u"version"_s, u"0.1.0"_s},
                              {u"role"_s, u"window"_s}});
        QVERIFY(pipe.waitFor(11));
        QCOMPARE(pipe.lines.at(0).value(u"id"_s).toInt(), 1);
        QVERIFY(pipe.lines.at(0).value(u"ok"_s).toBool());
        QCOMPARE(pipe.lines.at(0).value(u"result"_s).toObject().value(u"protocol"_s).toInt(), kivi::ipc::kProtocol);
        QCOMPARE(pipe.lines.at(0).value(u"result"_s).toObject().value(u"version"_s).toString(),
                 QCoreApplication::applicationVersion());
        const QStringList order{u"state"_s,  u"history"_s, u"shortcuts"_s, u"clipboard"_s, u"memory"_s,
                                u"privacy"_s, u"styles"_s,  u"usage"_s,     u"level"_s,     u"desktop"_s};
        for (int i = 0; i < order.size(); ++i)
            QCOMPARE(pipe.lines.at(i + 1).value(u"event"_s).toString(), order.at(i));
    }

    void outdatedHelloRefusesAnAppCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        bool appCommand = false;
        server.command(u"memory_delete"_s, [&](const QJsonObject &, Reply reply) {
            appCommand = true;
            reply(true, {}, {});
        });
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 1},
                              {u"command"_s, u"hello"_s},
                              {u"protocol"_s, 1},
                              {u"version"_s, u"0.1.0"_s},
                              {u"role"_s, u"window"_s}});
        QVERIFY(pipe.waitFor(1));
        pipe.send(QJsonObject{{u"id"_s, 2}, {u"command"_s, u"memory_delete"_s}, {u"itemId"_s, u"m_1"_s}});
        QVERIFY(pipe.waitFor(2));
        QVERIFY(!pipe.lines.at(1).value(u"ok"_s).toBool());
        QCOMPARE(pipe.lines.at(1).value(u"error"_s).toString(), kUpdated);
        QCOMPARE(pipe.lines.at(1).value(u"errorSource"_s).toString(), kUpdated);
        QVERIFY(!appCommand);
    }

    void publishReachesOnlyGreetedClients() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        int generation = 1;
        server.topic(u"state"_s, [&generation] { return QJsonObject{{u"n"_s, generation}}; });
        QVERIFY(server.listen(home.path));
        Pipe quiet;
        QVERIFY(quiet.open(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 1},
                              {u"command"_s, u"hello"_s},
                              {u"protocol"_s, kivi::ipc::kProtocol},
                              {u"version"_s, QCoreApplication::applicationVersion()},
                              {u"role"_s, u"window"_s}});
        // Hello already sends the current snapshot. Wait that out, then publish.
        QVERIFY(pipe.waitFor(2));
        QVERIFY(stayedQuiet(pipe));
        const int before = pipe.lines.size();
        generation = 2;
        server.publish(u"state"_s);
        QVERIFY(pipe.waitFor(before + 1));
        QCOMPARE(pipe.lines.at(before).value(u"event"_s).toString(), u"state"_s);
        QCOMPARE(pipe.lines.at(before).value(u"n"_s).toInt(), 2);
        QVERIFY(stayedQuiet(quiet));
        QCOMPARE(quiet.lines.size(), 0);
    }

    void clientThatLeftIsNotGreetedBack() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.topic(u"state"_s, [] { return QJsonObject{}; });
        int answered = 0;
        server.on(u"status"_s, kivi::ipc::Access::Control, [&answered](const QJsonObject &, const Reply &reply) {
            ++answered;
            reply(true, {}, {});
        });
        QVERIFY(server.listen(home.path));

        // Both lines and the hang-up reach the server before it reads either.
        QLocalSocket client;
        client.connectToServer(home.path);
        QCOMPARE(client.state(), QLocalSocket::ConnectedState);
        client.write("{\"id\":1,\"command\":\"status\"}\n{\"id\":2,\"command\":\"hello\",\"protocol\":2}\n");
        QVERIFY(client.waitForBytesWritten(1000));
        client.close();

        QTRY_COMPARE(answered, 1);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        server.publish(u"state"_s);
        server.publish(u"state"_s);
    }

    void controlErrorOmitsSource() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.on(u"start"_s, kivi::ipc::Access::Control, [](const QJsonObject &, Reply reply) {
            reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Sign in with your Sarvam account first."), {}, {}});
        });
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 3}, {u"command"_s, u"start"_s}});
        QVERIFY(pipe.waitFor(1));
        QCOMPARE(pipe.lines.at(0).value(u"error"_s).toString(), u"Sign in with your Sarvam account first."_s);
        QVERIFY(!pipe.lines.at(0).contains(u"errorSource"_s));
        QVERIFY(!pipe.lines.at(0).contains(u"errorArgs"_s));
    }

    void appErrorCarriesSourceAndRequestId() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QJsonObject seen;
        server.on(u"memory_delete"_s, kivi::ipc::Access::App, [&](const QJsonObject &request, Reply reply) {
            seen = request;
            reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Missing %1."), {u"m_1"_s}, {}});
        });
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 4},
                              {u"command"_s, u"hello"_s},
                              {u"protocol"_s, kivi::ipc::kProtocol},
                              {u"version"_s, QCoreApplication::applicationVersion()},
                              {u"role"_s, u"window"_s}});
        QVERIFY(pipe.waitFor(1));
        pipe.send(QJsonObject{{u"id"_s, 7}, {u"command"_s, u"memory_delete"_s}, {u"itemId"_s, u"m_1"_s}});
        QVERIFY(pipe.waitFor(2));
        const QJsonObject reply = pipe.lines.at(1);
        QCOMPARE(reply.value(u"id"_s).toInt(), 7);
        QVERIFY(!reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"error"_s).toString(), u"Missing m_1."_s);
        QCOMPARE(reply.value(u"errorSource"_s).toString(), u"Missing %1."_s);
        QCOMPARE(reply.value(u"errorArgs"_s).toArray().first().toString(), u"m_1"_s);
        QCOMPARE(seen.value(u"id"_s).toInt(), 7);
        QCOMPARE(seen.value(u"itemId"_s).toString(), u"m_1"_s);
        QVERIFY(seen.value(u"id"_s).toString() != u"m_1"_s);
    }

    void partialLineGetsNoReply() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.socket.write("{\"id\":1,\"command\":\"nope\"}");
        pipe.socket.flush();
        QVERIFY(stayedQuiet(pipe));
        QCOMPARE(pipe.lines.size(), 0);
    }

    void unknownCommandNamesItself() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.socket.write("not-an-object\n{\"id\":1,\"command\":\"nope\"}\n");
        pipe.socket.flush();
        QVERIFY(pipe.waitFor(1));
        QCOMPARE(pipe.lines.at(0).value(u"id"_s).toInt(), 1);
        QCOMPARE(pipe.lines.at(0).value(u"error"_s).toString(), u"Unknown command: nope"_s);
    }

    void shutdownIsAControlCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QSignalSpy shutdowns(&server, &kivi::ipc::Server::shutdownRequested);
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{u"id"_s, 1}, {u"command"_s, u"shutdown"_s}});
        QVERIFY(pipe.waitFor(1));
        QVERIFY(pipe.lines.at(0).value(u"ok"_s).toBool());
        QCOMPARE(pipe.lines.at(0).value(u"id"_s).toInt(), 1);
        QCOMPARE(shutdowns.count(), 1);
    }

    void statusReadsTheRegisteredCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.on(u"status"_s, kivi::ipc::Access::Control, [](const QJsonObject &, Reply reply) {
            reply(true, QJsonObject{{u"phase"_s, u"idle"_s}, {u"signedIn"_s, false}}, {});
        });
        QCOMPARE(server.status().value(u"phase"_s).toString(), u"idle"_s);
        QVERIFY(!server.status().value(u"signedIn"_s).toBool());
    }

    void everyRequestGetsOneReply() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QList<Reply> held;
        server.on(u"memory_get"_s, kivi::ipc::Access::App, [&](const QJsonObject &request, Reply reply) {
            const QString token = request.value(u"token"_s).toString();
            held.append([reply, token](bool, const QJsonObject &, const Message &) {
                reply(true, QJsonObject{{u"token"_s, token}}, {});
            });
        });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);

        QStringList tokens;
        client.request(u"memory_get"_s, {{u"token"_s, u"first"_s}}, nullptr,
                       [&](bool ok, const QJsonObject &result, const Message &) {
                           QVERIFY(ok);
                           tokens.append(result.value(u"token"_s).toString());
                       });
        client.request(u"memory_get"_s, {{u"token"_s, u"second"_s}}, nullptr,
                       [&](bool ok, const QJsonObject &result, const Message &) {
                           QVERIFY(ok);
                           tokens.append(result.value(u"token"_s).toString());
                       });
        QTRY_COMPARE_WITH_TIMEOUT(held.size(), 2, 1000);
        held.at(1)(true, {}, {});
        held.at(0)(true, {}, {});
        QTRY_COMPARE_WITH_TIMEOUT(tokens.size(), 2, 1000);
        QCOMPARE(tokens, QStringList({u"second"_s, u"first"_s}));
        QTimer quiet;
        quiet.setSingleShot(true);
        QSignalSpy waited(&quiet, &QTimer::timeout);
        quiet.start(kQuietMs);
        QVERIFY(waited.wait(kQuietMs + 50));
        QCOMPARE(tokens.size(), 2);
    }

    void settingsSetSendsOnlyGivenKeys() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QJsonObject seen;
        server.on(u"settings_set"_s, kivi::ipc::Access::App, [&](const QJsonObject &request, Reply reply) {
            seen = request;
            reply(true, {}, {});
        });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        bool answered = false;
        client.request(u"settings_set"_s, {{u"incognito"_s, true}}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &) { answered = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(answered, 1000);
        QCOMPARE(keysOf(seen), QStringList({u"command"_s, u"id"_s, u"incognito"_s}));
        QVERIFY(seen.value(u"incognito"_s).toBool());
        QVERIFY(seen.value(u"id"_s).isDouble());
    }

    void clientShowsTranslatedReplyAndState() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.topic(u"state"_s, [] {
            QJsonObject inner;
            kivi::ipc::insertError(inner, Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {u"room"_s}, {}},
                                   true);
            inner.insert(u"phase"_s, u"idle"_s);
            return QJsonObject{{u"state"_s, inner}};
        });
        server.on(u"memory_get"_s, kivi::ipc::Access::App, [](const QJsonObject &, Reply reply) {
            reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Missing %1."), {u"note"_s}, {}});
        });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client(u"window"_s);
        QSignalSpy events(&client, &kivi::ipc::Client::event);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(events.count() >= 1, 1000);
        QCOMPARE(events.first().at(0).toString(), u"state"_s);
        const QJsonObject payload = events.first().at(1).toJsonObject();
        const QJsonObject inner = payload.value(u"state"_s).toObject();
        QCOMPARE(inner.value(u"errorSource"_s).toString(), u"Could not hear %1."_s);
        QCOMPARE(kivi::ipc::shownError(inner), u"Could not hear room."_s);

        Message error;
        client.request(u"memory_get"_s, {}, nullptr, [&](bool ok, const QJsonObject &, const Message &got) {
            QVERIFY(!ok);
            error = got;
        });
        QTRY_VERIFY_WITH_TIMEOUT(!error.isEmpty(), 1000);
        QCOMPARE(error.english(), u"Missing note."_s);
    }

    void notRunningAnswersAtOnce() {
        kivi::ipc::Client client;
        int calls = 0;
        Message error;
        client.request(u"memory_get"_s, {}, nullptr, [&](bool ok, const QJsonObject &, const Message &got) {
            ++calls;
            QVERIFY(!ok);
            error = got;
        });
        QCOMPARE(calls, 1);
        QCOMPARE(error.english(), kNotRunning);
        QVERIFY(!client.connected());
        QVERIFY(!client.serviceFailed());
        QVERIFY(!client.outdated());
    }

    void replyDroppedWhenContextIsGone() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.on(u"memory_get"_s, kivi::ipc::Access::App, [&server](const QJsonObject &, Reply reply) {
            QTimer::singleShot(80, &server, [reply] { reply(true, QJsonObject{{u"n"_s, 1}}, {}); });
        });
        server.on(u"memory_delete"_s, kivi::ipc::Access::App, [&server](const QJsonObject &, Reply reply) {
            QTimer::singleShot(80, &server, [reply] { reply(true, QJsonObject{{u"n"_s, 2}}, {}); });
        });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);

        auto context = std::make_unique<QObject>();
        int bound = 0;
        int unbound = 0;
        client.request(u"memory_get"_s, {}, context.get(),
                       [&](bool, const QJsonObject &, const Message &) { ++bound; });
        client.request(u"memory_delete"_s, {}, nullptr,
                       [&](bool, const QJsonObject &, const Message &) { ++unbound; });
        context.reset();
        QTRY_COMPARE_WITH_TIMEOUT(unbound, 1, 1000);
        QTimer quiet;
        quiet.setSingleShot(true);
        QSignalSpy waited(&quiet, &QTimer::timeout);
        quiet.start(kQuietMs);
        QVERIFY(waited.wait(kQuietMs + 50));
        QCOMPARE(bound, 0);
    }

    void replyAfterClientIsGoneDoesNotRun() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        Reply held;
        server.on(u"memory_get"_s, kivi::ipc::Access::App,
                  [&](const QJsonObject &, Reply reply) { held = std::move(reply); });
        QVERIFY(server.listen(home.path));
        int flag = 0;
        {
            auto client = std::make_unique<kivi::ipc::Client>();
            client->connectToService();
            QTRY_VERIFY_WITH_TIMEOUT(client->connected(), 2000);
            client->request(u"memory_get"_s, {}, nullptr,
                            [&flag](bool, const QJsonObject &, const Message &) { flag = 1; });
            QTRY_VERIFY_WITH_TIMEOUT(static_cast<bool>(held), 1000);
        }
        held(true, {}, {});
        QTimer quiet;
        quiet.setSingleShot(true);
        QSignalSpy waited(&quiet, &QTimer::timeout);
        quiet.start(0);
        QVERIFY(waited.wait(kQuietMs));
        QCOMPARE(flag, 0);
    }

    void disconnectAnswersPendingUnlessContextIsGone() {
        Home home;
        QVERIFY(home.ok());
        auto server = listening(home.path);
        QVERIFY(server);
        server->on(u"memory_get"_s, kivi::ipc::Access::App, [](const QJsonObject &, Reply) {});
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        auto context = std::make_unique<QObject>();
        int bound = 0;
        int unbound = 0;
        Message error;
        client.request(u"memory_get"_s, {}, context.get(),
                       [&](bool, const QJsonObject &, const Message &) { ++bound; });
        client.request(u"memory_get"_s, {}, nullptr, [&](bool ok, const QJsonObject &, const Message &got) {
            ++unbound;
            QVERIFY(!ok);
            error = got;
        });
        context.reset();
        server.reset();
        QTRY_COMPARE_WITH_TIMEOUT(unbound, 1, 2000);
        QCOMPARE(error.english(), kNotRunning);
        QCOMPARE(bound, 0);
        QVERIFY(!client.connected());
    }

    void windowReconnectsWithoutAStarter() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Client client;
        client.connectToService();
        QSignalSpy changed(&client, &kivi::ipc::Client::connectedChanged);
        QVERIFY(!changed.wait(kQuietMs));
        QVERIFY(!client.serviceFailed());
        QVERIFY(!client.connected());
        auto server = listening(home.path);
        QVERIFY(server);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2500);
    }

    void windowRestartsADeadService() {
        Home home;
        QVERIFY(home.ok());
        std::unique_ptr<kivi::ipc::Server> server;
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                ++starts;
                server = std::make_unique<kivi::ipc::Server>();
                return server->listen(home.path);
            },
            kRetryMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QCOMPARE(starts, 1);

        server.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QCOMPARE(starts, 2);
        QVERIFY(!client.serviceFailed());
    }

    void windowBacksOffFromACrashingService() {
        Home home;
        QVERIFY(home.ok());
        std::unique_ptr<kivi::ipc::Server> server;
        QList<qint64> starts;
        QElapsedTimer clock;
        clock.start();
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                starts << clock.elapsed();
                server = std::make_unique<kivi::ipc::Server>();
                return server->listen(home.path);
            },
            kRetryMs);
        client.connectToService();
        for (int i = 0; i < 4; ++i) {
            QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
            server.reset();
            QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        }
        QCOMPARE(starts.size(), 4);
        QVERIFY2(starts.at(2) - starts.at(1) >= (kRetryMs << 1) * 9 / 10,
                 qPrintable(QString::number(starts.at(2) - starts.at(1))));
        QVERIFY2(starts.at(3) - starts.at(2) >= (kRetryMs << 2) * 19 / 20,
                 qPrintable(QString::number(starts.at(3) - starts.at(2))));

        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
        const int cap = kRetryMs * Kivi::kTimings.ipc.serviceRestartLongestFactor;
        QTimer held;
        held.setSingleShot(true);
        QSignalSpy elapsed(&held, &QTimer::timeout);
        held.start(cap + cap / 5);
        QVERIFY(elapsed.wait(cap + cap / 2));
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 1000);
        server.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
        server.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(starts.size(), 7, 4000);
        QVERIFY2(starts.at(6) - starts.at(5) < kRetryMs * 4, qPrintable(QString::number(starts.at(6) - starts.at(5))));
    }

    void refusedStartIsFailed() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.serviceFailed(), 2000);
        QVERIFY(!client.connected());
    }

    void crashingServiceCountsAsFailed() {
        Home home;
        QVERIFY(home.ok());
        std::unique_ptr<kivi::ipc::Server> server;
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                server = std::make_unique<kivi::ipc::Server>();
                return server->listen(home.path);
            },
            20);
        client.connectToService();
        for (int i = 0; i < 4; ++i) {
            QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
            server.reset();
            QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        }
        QVERIFY2(client.serviceFailed(), "a service that starts and then dies is not running");
    }

    void commandLineDoesNotRestartTheService() {
        Home home;
        QVERIFY(home.ok());
        {
            Scripted current;
            QVERIFY(current.listen(home.path));
            current.setState(stateBody("idle"));
            bool ok = false;
            const QJsonObject reply = kivi::ipc::requestSync(u"stop"_s, {}, &ok, 1000);
            QVERIFY(ok);
            QCOMPARE(reply.value(u"id"_s).toInt(), 1);
            QCOMPARE(current.count(u"hello"_s), 0);
            QCOMPARE(current.count(u"shutdown"_s), 0);
            QCOMPARE(current.count(u"stop"_s), 1);
        }

        Started old;
        QVERIFY2(old.start(u"kivi"_s, stateBody("idle"), false), qPrintable(old.process.errorString()));
        bool ok = false;
        const QJsonObject stopped = kivi::ipc::requestSync(u"stop"_s, {}, &ok, 1000);
        QVERIFY(ok);
        QCOMPARE(stopped.value(u"id"_s).toInt(), 1);
        QVERIFY(stayedUp(old.process));
        old.stop();
    }

    void requestSyncReportsAMissingService() {
        Home home;
        QVERIFY(home.ok());
        bool ok = true;
        const QJsonObject missing = kivi::ipc::requestSync(u"status"_s, {}, &ok, 200);
        QVERIFY(!ok);
        QCOMPARE(missing.value(u"error"_s).toString(), kNotRunning);
    }

    void requestSyncReportsSilence() {
        Home home;
        QVERIFY(home.ok());
        QLocalServer mute;
        QVERIFY(mute.listen(home.path));
        QObject::connect(&mute, &QLocalServer::newConnection, &mute, [&mute] {
            while (mute.nextPendingConnection()) {
            }
        });
        bool ok = true;
        const QJsonObject missing = kivi::ipc::requestSync(u"status"_s, {}, &ok, 200);
        QVERIFY(!ok);
        QCOMPARE(missing.value(u"error"_s).toString(), u"Kivi did not answer."_s);
    }

    void requestSyncSkipsEvents() {
        Home home;
        QVERIFY(home.ok());
        Scripted talking;
        QVERIFY(talking.listen(home.path));
        talking.setState(stateBody("listening"));
        bool ok = false;
        const QJsonObject reply = kivi::ipc::requestSync(u"status"_s, {}, &ok, 1000);
        QVERIFY(ok);
        QCOMPARE(reply.value(u"id"_s).toInt(), 1);
        QVERIFY(!reply.contains(u"event"_s));
    }

    void ensureServiceUsesARunningService() {
        Home home;
        QVERIFY(home.ok());
        auto server = listening(home.path);
        QVERIFY(server);
        const QString pidFile = home.dir.path() + u"/daemon.pid"_s;
        ScopedEnv pidEnv("KIVI_DAEMON_PIDFILE", pidFile.toUtf8());
        QString error;
        QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
        QVERIFY(error.isEmpty());
        QVERIFY(!QFile::exists(pidFile));
    }

    void ensureServiceStartsAMissingService() {
        Home home;
        QVERIFY(home.ok());
        const QString pidFile = home.dir.path() + u"/daemon.pid"_s;
        ScopedEnv pidEnv("KIVI_DAEMON_PIDFILE", pidFile.toUtf8());
        ScopedEnv listenEnv("KIVI_DAEMON_LISTEN", "1");
        QString error;
        QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
        const qint64 first = pidFrom(pidFile);
        QVERIFY(first > 1);
        error = u"unset"_s;
        QVERIFY(kivi::ipc::ensureService(&error));
        QCOMPARE(pidFrom(pidFile), first);
        stopPid(pidFile);
    }

    void startedServiceDropsTheCallersOutput() {
        Home home;
        QVERIFY(home.ok());
        const QString pidFile = home.dir.path() + u"/daemon.pid"_s;
        ScopedEnv pidEnv("KIVI_DAEMON_PIDFILE", pidFile.toUtf8());
        int fds[2] = {-1, -1};
        QVERIFY(::pipe(fds) == 0);
        ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&actions, fds[0]);
        if (fds[1] != STDOUT_FILENO)
            posix_spawn_file_actions_addclose(&actions, fds[1]);
        const QByteArray program = QCoreApplication::applicationFilePath().toLocal8Bit();
        const QByteArray flag = QByteArrayLiteral("--launch-service");
        char *argv[] = {const_cast<char *>(program.constData()), const_cast<char *>(flag.constData()), nullptr};
        pid_t child = 0;
        const int spawned = ::posix_spawn(&child, program.constData(), &actions, nullptr, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
        ::close(fds[1]);
        QVERIFY2(spawned == 0, qPrintable(QString::fromLocal8Bit(::strerror(spawned))));

        // QProcess reaps every child from the Qt event loop, so a notifier would
        // lose this one before waitpid. Stay on poll until the child is reaped.
        QByteArray got;
        bool eof = false;
        QElapsedTimer clock;
        clock.start();
        while (!eof && clock.elapsed() < 1500) {
            pollfd pfd {};
            pfd.fd = fds[0];
            pfd.events = POLLIN;
            const int left = 1500 - int(clock.elapsed());
            if (left <= 0 || ::poll(&pfd, 1, left) <= 0)
                break;
            char buf[256];
            const ssize_t n = ::read(fds[0], buf, sizeof(buf));
            if (n > 0)
                got.append(buf, int(n));
            else {
                eof = n == 0;
                break;
            }
        }
        ::close(fds[0]);
        int status = 0;
        QCOMPARE(::waitpid(child, &status, 0), child);
        QVERIFY2(eof, qPrintable(QString::fromUtf8(got)));
        QCOMPARE(got, QByteArray("started\n"));
        QTRY_VERIFY_WITH_TIMEOUT(pidFrom(pidFile) > 1, 2000);
        const qint64 pid = pidFrom(pidFile);
        const auto fdTarget = [pid](int fd) {
            return QFileInfo(u"/proc/%1/fd/%2"_s.arg(pid).arg(fd)).symLinkTarget();
        };
        QTRY_COMPARE_WITH_TIMEOUT(fdTarget(0), u"/dev/null"_s, 2000);
        QCOMPARE(fdTarget(1), u"/dev/null"_s);
        QCOMPARE(fdTarget(2), u"/dev/null"_s);
        stopPid(pidFile);
    }

    void newerWindowReplacesAnIdleOlderService() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.version = u"0.1.0"_s;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle", false, false, false, true));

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
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"shutdown"_s) == 1, 2000);
        QCOMPARE(older.count(u"settings_set"_s), 0);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QVERIFY(starts >= 1);
        QTRY_VERIFY_WITH_TIMEOUT(!settings.isEmpty(), 1000);
        QCOMPARE(keysOf(settings), QStringList({u"command"_s, u"id"_s, u"settings"_s}));
        QCOMPARE(settings.value(u"settings"_s).toObject(), (QJsonObject{{u"incognito"_s, true}}));
        QVERIFY(!client.outdated());
    }

    void newerWindowReplacesAnOlderVersion() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = kivi::ipc::kProtocol;
        older.version = u"0.1.0"_s;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle"));
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                older.server.close();
                return false;
            },
            kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_COMPARE_WITH_TIMEOUT(older.count(u"shutdown"_s), 1, 2000);
        QVERIFY(older.count(u"hello"_s) >= 1);
    }

    void newerWindowShowsTheOlderStateWhileBusy() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("listening"));
        kivi::ipc::Client client;
        QSignalSpy events(&client, &kivi::ipc::Client::event);
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(events.count() >= 1, 2000);
        QCOMPARE(events.first().at(0).toString(), u"state"_s);
        QCOMPARE(events.first().at(1).toJsonObject().value(u"state"_s).toObject().value(u"phase"_s).toString(),
                 u"listening"_s);
    }

    void newerWindowDoesNotReplaceWhileListening() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("listening"));
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
        QCOMPARE(starts, 0);
    }

    void newerWindowRefusesAnAppCommandWhileOlder() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("listening"));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        int refused = 0;
        client.request(u"memory_get"_s, {}, nullptr, [&](bool ok, const QJsonObject &, const Message &) {
            if (!ok)
                ++refused;
        });
        QCOMPARE(refused, 1);
        QCOMPARE(older.count(u"memory_get"_s), 0);
    }

    void newerWindowDoesNotReplaceWhileRetrying() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle", true));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
    }

    void newerWindowDoesNotReplaceWhileBusy() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle", false, true));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
    }

    void newerWindowDoesNotReplaceWhileOauthPending() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle", false, false, true));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
    }

    void newerWindowDoesNotReplaceWhileAnEmailCodeIsPending() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        QJsonObject waiting = stateBody("idle");
        waiting.insert(u"otpSent"_s, true);
        older.setState(waiting);
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
    }

    void newerWindowReplacesOnceTheOlderServiceIsIdle() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("listening"));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        older.setState(stateBody("idle"));
        QTRY_COMPARE_WITH_TIMEOUT(older.count(u"shutdown"_s), 1, 2000);
    }

    void olderWindowSendsNoAppCommands() {
        Home home;
        QVERIFY(home.ok());
        Scripted newer;
        newer.protocol = 3;
        newer.version = u"9.0.0"_s;
        QVERIFY(newer.listen(home.path));
        newer.setState(stateBody("idle"));
        kivi::ipc::Client client;
        QSignalSpy newerSignal(&client, &kivi::ipc::Client::serviceIsNewer);
        int starts = 0;
        client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.outdated(), 2000);
        QCOMPARE(newerSignal.count(), 1);
        QVERIFY(!client.connected());
        Message error;
        int calls = 0;
        client.request(u"memory_get"_s, {}, nullptr, [&](bool ok, const QJsonObject &, const Message &got) {
            ++calls;
            QVERIFY(!ok);
            error = got;
        });
        QCOMPARE(calls, 1);
        QCOMPARE(error.english(), kUpdated);
        QCOMPARE(newer.count(u"memory_get"_s), 0);
        QCOMPARE(newer.count(u"shutdown"_s), 0);
        QCOMPARE(starts, 0);
        QVERIFY(stayedWithoutShutdown(newer));
        QCOMPARE(starts, 0);
    }

    void pillDoesNotReplaceTheService() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle", false, false, false, true));
        int starts = 0;
        kivi::ipc::Client pill(u"pill"_s);
        pill.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
        pill.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
        QCOMPARE(starts, 0);
        QVERIFY(!pill.connected());
        QVERIFY(!pill.outdated());
    }

    void oldServiceIsSignalledOnlyWhenIdleAndNamedKivi() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY2(peer.start(u"kivi"_s, stateBody("listening"), false), qPrintable(peer.process.errorString()));
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QVERIFY(stayedUp(peer.process));
        QCOMPARE(starts, 0);

        QVERIFY(peer.setState(stateBody("idle", true)));
        QVERIFY(stayedUp(peer.process));
        QVERIFY(peer.setState(stateBody("idle", false, true)));
        QVERIFY(stayedUp(peer.process));
        QVERIFY(peer.setState(stateBody("idle", false, false, true)));
        QVERIFY(stayedUp(peer.process));
        QVERIFY(peer.setState(stateBody("idle")));
        expectSignalled(peer.process);
    }

    void deletedKiviIsStillTheSameProgram() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY(peer.start(u"kivi"_s, stateBody("listening"), false));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QVERIFY(QFile::remove(peer.exe));
        QVERIFY(peer.setState(stateBody("idle")));
        expectSignalled(peer.process);
    }

    void oldServiceNotNamedKiviIsLeftRunning() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY2(peer.start(u"old-service"_s, stateBody("idle"), false), qPrintable(peer.process.errorString()));
        kivi::ipc::Client client;
        int starts = 0;
        client.keepServiceRunning([&] { ++starts; return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QVERIFY(stayedUp(peer.process));
        QCOMPARE(starts, 0);
        peer.stop();
    }

    void oldServiceIsSignalledOnlyOnce() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY(peer.start(u"kivi"_s, stateBody("idle"), true));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, kRetryMs, kSettleMs);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(peer.terms() >= 1, 2000);
        QVERIFY(peer.setState(stateBody("idle")));
        QVERIFY(stayedUp(peer.process));
        QCOMPARE(peer.terms(), 1);
        QVERIFY(peer.alive());
        peer.stop();
    }

    void windowWithoutAStarterDoesNotReplace() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle"));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(u"hello"_s) >= 1, 2000);
        QVERIFY(stayedWithoutShutdown(older));
        QVERIFY(!client.connected());
    }
};

int main(int argc, char **argv) {
    if (argc > 1 && qstrcmp(argv[1], "--daemon") == 0)
        return runDaemon();
    if (argc > 1 && qstrcmp(argv[1], "--launch-service") == 0)
        return launchService(argc, argv);
    if (argc > 1 && qstrcmp(argv[1], "--hold-lock") == 0)
        return holdLock(argc, argv);
    if (qEnvironmentVariableIsSet("KIVI_FAKE_OLD_SERVICE"))
        return runFakeOldService(argc, argv);
    QCoreApplication app(argc, argv);
    app.setApplicationVersion(u"0.2.0"_s);
    IpcLinkTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "ipc_link_tests.moc"
