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

#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "core/paths.h"
#include "core/types.h"
#include "ipc/client.h"
#include "ipc/oneshot.h"
#include "ipc/protocol.h"
#include "ipc/server.h"

#include "support/files.h"

using namespace support;

extern char **environ;

namespace {

const QString kUpdated = QStringLiteral("Kivi was updated. Close this window and open it again.");
const QString kNotRunning = QStringLiteral("Kivi is not running.");

QJsonObject stateBody(const char *phase, bool retrying = false, bool busy = false, bool oauth = false,
                      bool incognito = false) {
    return {{QStringLiteral("phase"), QString::fromLatin1(phase)},
            {QStringLiteral("retrying"), retrying},
            {QStringLiteral("busy"), busy},
            {QStringLiteral("oauthPending"), oauth},
            {QStringLiteral("settings"), QJsonObject{{QStringLiteral("incognito"), incognito}}}};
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
        : socket("KIVI_SOCKET_PATH", (dir.path() + QStringLiteral("/control.sock")).toUtf8()),
          path(dir.path() + QStringLiteral("/control.sock")) {}

    bool ok() const { return dir.isValid(); }
};

class Pipe {
public:
    QLocalSocket socket;
    QByteArray buffer;
    QList<QJsonObject> lines;

    bool open(const QString &path) {
        socket.connectToServer(path);
        return QTest::qWaitFor([this] { return socket.state() == QLocalSocket::ConnectedState; }, 1000);
    }

    void send(const QJsonObject &object) { kivi::ipc::writeLine(socket, object); }

    bool wait(int count, int ms = 1000) {
        return QTest::qWaitFor(
            [&] {
                buffer.append(socket.readAll());
                lines += kivi::ipc::takeLines(buffer);
                return lines.size() >= count;
            },
            ms);
    }
};

class Scripted {
public:
    QLocalServer server;
    QList<QPointer<QLocalSocket>> clients;
    QList<QJsonObject> requests;
    QHash<QLocalSocket *, QByteArray> buffers;
    int protocol = 2;
    QString version = QStringLiteral("0.2.0");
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
        const QJsonObject event{{QStringLiteral("event"), QStringLiteral("state")}, {QStringLiteral("state"), body}};
        for (const QPointer<QLocalSocket> &socket : clients) {
            if (socket)
                kivi::ipc::writeLine(*socket, event);
        }
    }

    void accept() {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            clients.append(socket);
            if (pushState)
                kivi::ipc::writeLine(*socket, QJsonObject{{QStringLiteral("event"), QStringLiteral("state")},
                                                          {QStringLiteral("state"), state}});
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [this, socket] { read(socket); });
            QObject::connect(socket, &QLocalSocket::disconnected, socket, [socket] { socket->deleteLater(); });
        }
    }

    void read(QLocalSocket *socket) {
        QByteArray &buffer = buffers[socket];
        buffer.append(socket->readAll());
        const QList<QJsonObject> lines = kivi::ipc::takeLines(buffer);
        for (const QJsonObject &request : lines) {
            requests.append(request);
            const QString command = request.value(QStringLiteral("command")).toString();
            if (command == QLatin1String("hello")) {
                QJsonObject reply{{QStringLiteral("id"), request.value(QStringLiteral("id"))}};
                if (knownHello) {
                    reply.insert(QStringLiteral("ok"), true);
                    reply.insert(QStringLiteral("result"),
                                 QJsonObject{{QStringLiteral("protocol"), protocol},
                                             {QStringLiteral("version"), version}});
                } else {
                    reply.insert(QStringLiteral("ok"), false);
                    reply.insert(QStringLiteral("error"), QStringLiteral("Unknown command: hello"));
                }
                kivi::ipc::writeLine(*socket, reply);
            } else if (command == QLatin1String("shutdown") && closeOnShutdown) {
                kivi::ipc::writeLine(*socket, QJsonObject{{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                                                          {QStringLiteral("ok"), true}});
                const QString name = server.fullServerName();
                server.close();
                QLocalServer::removeServer(name);
                for (const QPointer<QLocalSocket> &client : clients) {
                    if (client)
                        client->abort();
                }
            } else {
                kivi::ipc::writeLine(*socket, QJsonObject{{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                                                          {QStringLiteral("ok"), true},
                                                          {QStringLiteral("result"), QJsonObject{}}});
            }
        }
    }

    int count(const QString &command) const {
        int n = 0;
        for (const QJsonObject &request : requests) {
            if (request.value(QStringLiteral("command")).toString() == command)
                ++n;
        }
        return n;
    }
};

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
        ready = dir.filePath(QStringLiteral("ready"));
        stateFile = dir.filePath(QStringLiteral("state.json"));
        sawHello = dir.filePath(QStringLiteral("saw-hello"));
        termCount = dir.filePath(QStringLiteral("terms"));
        if (!write(stateFile, QJsonDocument(initial).toJson(QJsonDocument::Compact)))
            return false;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("KIVI_FAKE_OLD_SERVICE"), QStringLiteral("1"));
        env.insert(QStringLiteral("KIVI_SOCKET_PATH"), qEnvironmentVariable("KIVI_SOCKET_PATH"));
        env.insert(QStringLiteral("KIVI_FAKE_READY"), ready);
        env.insert(QStringLiteral("KIVI_FAKE_STATE"), stateFile);
        env.insert(QStringLiteral("KIVI_FAKE_SAW_HELLO"), sawHello);
        env.insert(QStringLiteral("KIVI_FAKE_TERM_COUNT"), termCount);
        if (countTerm)
            env.insert(QStringLiteral("KIVI_FAKE_COUNT_TERM"), QStringLiteral("1"));
        process.setProcessEnvironment(env);
        process.start(exe, {});
        return process.waitForStarted(2000)
               && QTest::qWaitFor([&] { return QFileInfo(ready).size() > 0; }, 3000);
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
        process.waitForFinished(2000);
    }
};

qint64 pidFrom(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toLongLong() : 0;
}

void stopPid(const QString &path) {
    const qint64 pid = pidFrom(path);
    if (pid <= 1)
        return;
    ::kill(static_cast<pid_t>(pid), SIGTERM);
    for (int i = 0; i < 50 && QFile::exists(QStringLiteral("/proc/%1").arg(pid)); ++i)
        QTest::qWait(20);
}

std::unique_ptr<kivi::ipc::Server> listening(const QString &path) {
    auto server = std::make_unique<kivi::ipc::Server>();
    if (!server->listen(path))
        return nullptr;
    return server;
}

void registerControl(kivi::ipc::Server &server, QStringList *seen) {
    const QStringList commands{QStringLiteral("status"),          QStringLiteral("start"),
                               QStringLiteral("stop"),            QStringLiteral("toggle"),
                               QStringLiteral("cancel"),          QStringLiteral("edit_start"),
                               QStringLiteral("edit_toggle"),     QStringLiteral("edit_stop"),
                               QStringLiteral("edit_cancel"),     QStringLiteral("clipboard_record")};
    for (const QString &command : commands) {
        server.on(command, kivi::ipc::Access::Control,
                  [seen, command](const QJsonObject &, Reply reply) {
                      if (seen)
                          seen->append(command);
                      reply(true, QJsonObject{{QStringLiteral("phase"), QStringLiteral("idle")}}, {});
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
    if (!::getenv("KIVI_DAEMON_LISTEN")) {
        ::sleep(20);
        return 0;
    }
    int argc = 1;
    char name[] = "kivi";
    char *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    const QString path = KiviPaths::socketPath();
    QDir().mkpath(QFileInfo(path).path());
    QLocalServer::removeServer(path);
    QLocalServer server;
    if (!server.listen(path))
        return 2;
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
        const QJsonObject event{{QStringLiteral("event"), QStringLiteral("state")},
                                {QStringLiteral("state"), QJsonDocument::fromJson(body).object()}};
        for (const QPointer<QLocalSocket> &socket : clients) {
            if (socket)
                kivi::ipc::writeLine(*socket, event);
        }
    };
    const auto pushCurrent = [&](QLocalSocket *socket) {
        if (lastState.isEmpty())
            return;
        kivi::ipc::writeLine(*socket, QJsonObject{{QStringLiteral("event"), QStringLiteral("state")},
                                                   {QStringLiteral("state"), QJsonDocument::fromJson(lastState).object()}});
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
                    const QString command = request.value(QStringLiteral("command")).toString();
                    QJsonObject reply{{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                                      {QStringLiteral("ok"), true},
                                      {QStringLiteral("result"), QJsonObject{}}};
                    if (command == QLatin1String("hello")) {
                        reply.insert(QStringLiteral("ok"), false);
                        reply.remove(QStringLiteral("result"));
                        reply.insert(QStringLiteral("error"), QStringLiteral("Unknown command: hello"));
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

} // namespace

class IpcLinkTests : public QObject {
    Q_OBJECT

private slots:
    void shownErrorUsesSourceAndArgs() {
        QCOMPARE(kivi::ipc::shownError(QJsonObject{{QStringLiteral("error"), QStringLiteral("plain")}}),
                 QStringLiteral("plain"));
        const QJsonObject translated{{QStringLiteral("error"), QStringLiteral("ENGLISH")},
                                     {QStringLiteral("errorSource"), QStringLiteral("Saved %1 and %2.")},
                                     {QStringLiteral("errorArgs"), QJsonArray{QStringLiteral("a"), QStringLiteral("b")}}};
        QCOMPARE(kivi::ipc::shownError(translated), QStringLiteral("Saved a and b."));
        QCOMPARE(kivi::ipc::updatedMessage().english(), kUpdated);
    }

    void insertErrorKeepsEnglishBesideSource() {
        QJsonObject object;
        kivi::ipc::insertError(object,
                               Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {QStringLiteral("room")}, {}},
                               true);
        QCOMPARE(object.value(QStringLiteral("error")).toString(), QStringLiteral("Could not hear room."));
        QCOMPARE(object.value(QStringLiteral("errorSource")).toString(), QStringLiteral("Could not hear %1."));
        QCOMPARE(object.value(QStringLiteral("errorArgs")).toArray().first().toString(), QStringLiteral("room"));

        QJsonObject raw;
        kivi::ipc::insertError(raw, Message::text(QStringLiteral("server said no")), true);
        QCOMPARE(raw.value(QStringLiteral("error")).toString(), QStringLiteral("server said no"));
        QVERIFY(!raw.contains(QStringLiteral("errorSource")));

        QJsonObject hidden;
        kivi::ipc::insertError(hidden,
                               Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {QStringLiteral("room")}, {}},
                               false);
        QVERIFY(!hidden.contains(QStringLiteral("errorSource")));
        QCOMPARE(hidden.value(QStringLiteral("error")).toString(), QStringLiteral("Could not hear room."));
    }

    void linesAreOneObjectEach() {
        QByteArray buffer = "not json\n{\"a\":1}\n{\"b\":";
        QList<QJsonObject> lines = kivi::ipc::takeLines(buffer);
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.at(0).value(QStringLiteral("a")).toInt(), 1);
        QCOMPARE(buffer, QByteArray("{\"b\":"));
        buffer += "2}\n\n";
        lines = kivi::ipc::takeLines(buffer);
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.at(0).value(QStringLiteral("b")).toInt(), 2);
        QVERIFY(buffer.isEmpty());
    }

    void lockFileKeepsTheSocketWithItsOwner() {
        Home home;
        QVERIFY(home.ok());
        auto first = std::make_unique<kivi::ipc::Server>();
        QVERIFY(first->listen(home.path));
        QVERIFY(QFile::exists(home.path + QStringLiteral(".lock")));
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
        env.insert(QStringLiteral("KIVI_LOCK_PATH"), home.path + QStringLiteral(".lock"));
        holder.setProcessEnvironment(env);
        holder.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--hold-lock")});
        QVERIFY(holder.waitForStarted(2000));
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
        QVERIFY(probe.waitForConnected(500));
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
        server.command(QStringLiteral("memory_get"), [](const QJsonObject &, Reply reply) {
            reply(true, {}, {});
        });
        QVERIFY(server.listen(home.path));

        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        for (const QString &command : {QStringLiteral("status"), QStringLiteral("start"), QStringLiteral("stop"),
                                       QStringLiteral("toggle"), QStringLiteral("cancel"), QStringLiteral("edit_start"),
                                       QStringLiteral("edit_toggle"), QStringLiteral("edit_stop"),
                                       QStringLiteral("edit_cancel"), QStringLiteral("clipboard_record")}) {
            pipe.send(QJsonObject{{QStringLiteral("id"), 7}, {QStringLiteral("command"), command}});
        }
        QVERIFY(pipe.wait(10));
        for (int i = 0; i < 10; ++i) {
            QCOMPARE(pipe.lines.at(i).value(QStringLiteral("id")).toInt(), 7);
            QVERIFY(pipe.lines.at(i).value(QStringLiteral("ok")).toBool());
            QVERIFY(!pipe.lines.at(i).contains(QStringLiteral("errorSource")));
            QVERIFY(!pipe.lines.at(i).contains(QStringLiteral("event")));
        }
        QCOMPARE(seen.size(), 10);

        pipe.send(QJsonObject{{QStringLiteral("id"), 8}, {QStringLiteral("command"), QStringLiteral("memory_get")}});
        QVERIFY(pipe.wait(11));
        QVERIFY(!pipe.lines.at(10).value(QStringLiteral("ok")).toBool());
        QCOMPARE(pipe.lines.at(10).value(QStringLiteral("error")).toString(), kUpdated);
        QCOMPARE(pipe.lines.at(10).value(QStringLiteral("id")).toInt(), 8);
    }

    void helloThenSnapshotsInOrder() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        int generation = 1;
        const QStringList scrambled{QStringLiteral("usage"),  QStringLiteral("level"),   QStringLiteral("state"),
                                    QStringLiteral("history"), QStringLiteral("desktop"), QStringLiteral("shortcuts"),
                                    QStringLiteral("clipboard"), QStringLiteral("memory"), QStringLiteral("privacy"),
                                    QStringLiteral("styles")};
        for (const QString &topic : scrambled) {
            server.topic(topic, [&generation, topic] {
                return QJsonObject{{QStringLiteral("topic"), topic}, {QStringLiteral("n"), generation}};
            });
        }
        bool appCommand = false;
        server.command(QStringLiteral("memory_delete"), [&](const QJsonObject &, Reply reply) {
            appCommand = true;
            reply(true, {}, {});
        });
        QVERIFY(server.listen(home.path));

        Pipe quiet;
        QVERIFY(quiet.open(home.path));
        QTest::qWait(80);
        quiet.buffer.append(quiet.socket.readAll());
        QVERIFY(kivi::ipc::takeLines(quiet.buffer).isEmpty());

        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{QStringLiteral("id"), 1},
                              {QStringLiteral("command"), QStringLiteral("hello")},
                              {QStringLiteral("protocol"), 1},
                              {QStringLiteral("version"), QStringLiteral("0.1.0")},
                              {QStringLiteral("role"), QStringLiteral("window")}});
        QVERIFY(pipe.wait(11));
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("id")).toInt(), 1);
        QVERIFY(pipe.lines.at(0).value(QStringLiteral("ok")).toBool());
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("result")).toObject().value(QStringLiteral("protocol")).toInt(),
                 kivi::ipc::kProtocol);
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("result")).toObject().value(QStringLiteral("version")).toString(),
                 QCoreApplication::applicationVersion());
        const QStringList order{QStringLiteral("state"),    QStringLiteral("history"), QStringLiteral("shortcuts"),
                                QStringLiteral("clipboard"), QStringLiteral("memory"),  QStringLiteral("privacy"),
                                QStringLiteral("styles"),    QStringLiteral("usage"),   QStringLiteral("level"),
                                QStringLiteral("desktop")};
        for (int i = 0; i < order.size(); ++i)
            QCOMPARE(pipe.lines.at(i + 1).value(QStringLiteral("event")).toString(), order.at(i));

        pipe.send(QJsonObject{{QStringLiteral("id"), 2},
                              {QStringLiteral("command"), QStringLiteral("memory_delete")},
                              {QStringLiteral("itemId"), QStringLiteral("m_1")}});
        QVERIFY(pipe.wait(12));
        QVERIFY(!pipe.lines.at(11).value(QStringLiteral("ok")).toBool());
        QCOMPARE(pipe.lines.at(11).value(QStringLiteral("error")).toString(), kUpdated);
        QCOMPARE(pipe.lines.at(11).value(QStringLiteral("errorSource")).toString(), kUpdated);
        QVERIFY(!appCommand);

        generation = 2;
        server.publish(QStringLiteral("state"));
        QVERIFY(pipe.wait(13));
        QCOMPARE(pipe.lines.at(12).value(QStringLiteral("event")).toString(), QStringLiteral("state"));
        QCOMPARE(pipe.lines.at(12).value(QStringLiteral("n")).toInt(), 2);
        QTest::qWait(50);
        quiet.buffer.append(quiet.socket.readAll());
        QVERIFY(kivi::ipc::takeLines(quiet.buffer).isEmpty());
    }

    void appErrorCarriesSourceAndRequestId() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QJsonObject seen;
        server.on(QStringLiteral("memory_delete"), kivi::ipc::Access::App,
                  [&](const QJsonObject &request, Reply reply) {
                      seen = request;
                      reply(false, {},
                            Message{QT_TRANSLATE_NOOP("Kivi", "Missing %1."), {QStringLiteral("m_1")}, {}});
                  });
        server.on(QStringLiteral("start"), kivi::ipc::Access::Control,
                  [](const QJsonObject &, Reply reply) {
                      reply(false, {},
                            Message{QT_TRANSLATE_NOOP("Kivi", "Sign in with your Sarvam account first."), {}, {}});
                  });
        QVERIFY(server.listen(home.path));

        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{QStringLiteral("id"), 3}, {QStringLiteral("command"), QStringLiteral("start")}});
        QVERIFY(pipe.wait(1));
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in with your Sarvam account first."));
        QVERIFY(!pipe.lines.at(0).contains(QStringLiteral("errorSource")));
        QVERIFY(!pipe.lines.at(0).contains(QStringLiteral("errorArgs")));

        pipe.send(QJsonObject{{QStringLiteral("id"), 4},
                              {QStringLiteral("command"), QStringLiteral("hello")},
                              {QStringLiteral("protocol"), kivi::ipc::kProtocol},
                              {QStringLiteral("version"), QCoreApplication::applicationVersion()},
                              {QStringLiteral("role"), QStringLiteral("window")}});
        QVERIFY(pipe.wait(2));
        pipe.send(QJsonObject{{QStringLiteral("id"), 7},
                              {QStringLiteral("command"), QStringLiteral("memory_delete")},
                              {QStringLiteral("itemId"), QStringLiteral("m_1")}});
        QVERIFY(pipe.wait(3));
        const QJsonObject reply = pipe.lines.at(2);
        QCOMPARE(reply.value(QStringLiteral("id")).toInt(), 7);
        QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("Missing m_1."));
        QCOMPARE(reply.value(QStringLiteral("errorSource")).toString(), QStringLiteral("Missing %1."));
        QCOMPARE(reply.value(QStringLiteral("errorArgs")).toArray().first().toString(), QStringLiteral("m_1"));
        QCOMPARE(seen.value(QStringLiteral("id")).toInt(), 7);
        QCOMPARE(seen.value(QStringLiteral("itemId")).toString(), QStringLiteral("m_1"));
        QVERIFY(seen.value(QStringLiteral("id")).toString() != QStringLiteral("m_1"));
    }

    void partialLineAndUnknownCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.socket.write("{\"id\":1,\"command\":\"nope\"}");
        pipe.socket.flush();
        QTest::qWait(40);
        QVERIFY(pipe.lines.isEmpty());
        pipe.socket.write("\nnot-an-object\n");
        pipe.socket.flush();
        QVERIFY(pipe.wait(1));
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("id")).toInt(), 1);
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("error")).toString(), QStringLiteral("Unknown command: nope"));
    }

    void shutdownIsAControlCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QSignalSpy shutdowns(&server, &kivi::ipc::Server::shutdownRequested);
        QVERIFY(server.listen(home.path));
        Pipe pipe;
        QVERIFY(pipe.open(home.path));
        pipe.send(QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("command"), QStringLiteral("shutdown")}});
        QVERIFY(pipe.wait(1));
        QVERIFY(pipe.lines.at(0).value(QStringLiteral("ok")).toBool());
        QCOMPARE(pipe.lines.at(0).value(QStringLiteral("id")).toInt(), 1);
        QCOMPARE(shutdowns.count(), 1);
    }

    void statusReadsTheRegisteredCommand() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.on(QStringLiteral("status"), kivi::ipc::Access::Control,
                  [](const QJsonObject &, Reply reply) {
                      reply(true, QJsonObject{{QStringLiteral("phase"), QStringLiteral("idle")},
                                              {QStringLiteral("signedIn"), false}},
                            {});
                  });
        QCOMPARE(server.status().value(QStringLiteral("phase")).toString(), QStringLiteral("idle"));
        QVERIFY(!server.status().value(QStringLiteral("signedIn")).toBool());
    }

    void everyRequestGetsOneReply() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QList<Reply> held;
        server.on(QStringLiteral("memory_get"), kivi::ipc::Access::App,
                  [&](const QJsonObject &request, Reply reply) {
                      held.append([reply, token = request.value(QStringLiteral("token")).toString()](
                                      bool, const QJsonObject &, const Message &) {
                          reply(true, QJsonObject{{QStringLiteral("token"), token}}, {});
                      });
                  });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        QSignalSpy connected(&client, &kivi::ipc::Client::connectedChanged);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        Q_UNUSED(connected)

        QStringList tokens;
        client.request(QStringLiteral("memory_get"), {{QStringLiteral("token"), QStringLiteral("first")}}, nullptr,
                       [&](bool ok, const QJsonObject &result, const Message &) {
                           QVERIFY(ok);
                           tokens.append(result.value(QStringLiteral("token")).toString());
                       });
        client.request(QStringLiteral("memory_get"), {{QStringLiteral("token"), QStringLiteral("second")}}, nullptr,
                       [&](bool ok, const QJsonObject &result, const Message &) {
                           QVERIFY(ok);
                           tokens.append(result.value(QStringLiteral("token")).toString());
                       });
        QTRY_COMPARE_WITH_TIMEOUT(held.size(), 2, 1000);
        held.at(1)(true, {}, {});
        held.at(0)(true, {}, {});
        QTRY_COMPARE_WITH_TIMEOUT(tokens.size(), 2, 1000);
        QCOMPARE(tokens, QStringList({QStringLiteral("second"), QStringLiteral("first")}));
        QTest::qWait(40);
        QCOMPARE(tokens.size(), 2);
    }

    void settingsSetSendsOnlyGivenKeys() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        QJsonObject seen;
        server.on(QStringLiteral("settings_set"), kivi::ipc::Access::App,
                  [&](const QJsonObject &request, Reply reply) {
                      seen = request;
                      reply(true, {}, {});
                  });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        bool answered = false;
        client.request(QStringLiteral("settings_set"), {{QStringLiteral("incognito"), true}}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &) { answered = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(answered, 1000);
        QCOMPARE(keysOf(seen), QStringList({QStringLiteral("command"), QStringLiteral("id"), QStringLiteral("incognito")}));
        QVERIFY(seen.value(QStringLiteral("incognito")).toBool());
        QVERIFY(seen.value(QStringLiteral("id")).isDouble());
    }

    void clientShowsTranslatedReplyAndState() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        server.topic(QStringLiteral("state"), [] {
            QJsonObject inner;
            kivi::ipc::insertError(inner,
                                   Message{QT_TRANSLATE_NOOP("Kivi", "Could not hear %1."), {QStringLiteral("room")}, {}},
                                   true);
            inner.insert(QStringLiteral("phase"), QStringLiteral("idle"));
            return QJsonObject{{QStringLiteral("state"), inner}};
        });
        server.on(QStringLiteral("memory_get"), kivi::ipc::Access::App,
                  [](const QJsonObject &, Reply reply) {
                      reply(false, {},
                            Message{QT_TRANSLATE_NOOP("Kivi", "Missing %1."), {QStringLiteral("note")}, {}});
                  });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client(QStringLiteral("window"));
        QSignalSpy events(&client, &kivi::ipc::Client::event);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(events.count() >= 1, 1000);
        QCOMPARE(events.first().at(0).toString(), QStringLiteral("state"));
        const QJsonObject payload = events.first().at(1).toJsonObject();
        const QJsonObject inner = payload.value(QStringLiteral("state")).toObject();
        QCOMPARE(inner.value(QStringLiteral("errorSource")).toString(), QStringLiteral("Could not hear %1."));
        QCOMPARE(kivi::ipc::shownError(inner), QStringLiteral("Could not hear room."));

        Message error;
        client.request(QStringLiteral("memory_get"), {}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &got) {
                           QVERIFY(!ok);
                           error = got;
                       });
        QTRY_VERIFY_WITH_TIMEOUT(!error.isEmpty(), 1000);
        QCOMPARE(error.english(), QStringLiteral("Missing note."));
    }

    void notRunningAnswersAtOnce() {
        kivi::ipc::Client client;
        int calls = 0;
        Message error;
        client.request(QStringLiteral("memory_get"), {}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &got) {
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
        server.on(QStringLiteral("memory_get"), kivi::ipc::Access::App,
                  [](const QJsonObject &, Reply reply) {
                      QTimer::singleShot(80, [reply] { reply(true, QJsonObject{{QStringLiteral("n"), 1}}, {}); });
                  });
        server.on(QStringLiteral("memory_delete"), kivi::ipc::Access::App,
                  [](const QJsonObject &, Reply reply) {
                      QTimer::singleShot(80, [reply] { reply(true, QJsonObject{{QStringLiteral("n"), 2}}, {}); });
                  });
        QVERIFY(server.listen(home.path));
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);

        auto *context = new QObject;
        int bound = 0;
        int unbound = 0;
        client.request(QStringLiteral("memory_get"), {}, context,
                       [&](bool, const QJsonObject &, const Message &) { ++bound; });
        client.request(QStringLiteral("memory_delete"), {}, nullptr,
                       [&](bool, const QJsonObject &, const Message &) { ++unbound; });
        delete context;
        QTRY_COMPARE_WITH_TIMEOUT(unbound, 1, 1000);
        QCOMPARE(bound, 0);
        QTest::qWait(40);
        QCOMPARE(bound, 0);
    }

    void replyAfterClientIsGoneDoesNotRun() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Server server;
        Reply held;
        server.on(QStringLiteral("memory_get"), kivi::ipc::Access::App,
                  [&](const QJsonObject &, Reply reply) { held = std::move(reply); });
        QVERIFY(server.listen(home.path));
        auto *flag = new int(0);
        auto *client = new kivi::ipc::Client;
        client->connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client->connected(), 2000);
        client->request(QStringLiteral("memory_get"), {}, nullptr,
                        [flag](bool, const QJsonObject &, const Message &) { *flag = 1; });
        QTRY_VERIFY_WITH_TIMEOUT(static_cast<bool>(held), 1000);
        delete client;
        held(true, {}, {});
        QCOMPARE(*flag, 0);
        delete flag;
        QCoreApplication::processEvents();
    }

    void disconnectAnswersPendingUnlessContextIsGone() {
        Home home;
        QVERIFY(home.ok());
        auto server = listening(home.path);
        QVERIFY(server);
        server->on(QStringLiteral("memory_get"), kivi::ipc::Access::App,
                   [](const QJsonObject &, Reply) {});
        kivi::ipc::Client client;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        auto *context = new QObject;
        int bound = 0;
        int unbound = 0;
        Message error;
        client.request(QStringLiteral("memory_get"), {}, context,
                       [&](bool, const QJsonObject &, const Message &) { ++bound; });
        client.request(QStringLiteral("memory_get"), {}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &got) {
                           ++unbound;
                           QVERIFY(!ok);
                           error = got;
                       });
        delete context;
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
        QTest::qWait(200);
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
            100);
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
            100);
        client.connectToService();
        const auto crash = [&] {
            if (!QTest::qWaitFor([&] { return client.connected(); }, 4000))
                return false;
            server.reset();
            return QTest::qWaitFor([&] { return !client.connected(); }, 2000);
        };
        for (int i = 0; i < 4; ++i)
            QVERIFY(crash());
        QCOMPARE(starts.size(), 4);
        QVERIFY2(starts.at(2) - starts.at(1) >= 180, qPrintable(QString::number(starts.at(2) - starts.at(1))));
        QVERIFY2(starts.at(3) - starts.at(2) >= 380, qPrintable(QString::number(starts.at(3) - starts.at(2))));

        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
        QTest::qWait(1700);
        QVERIFY(crash());
        QVERIFY(crash());
        QTRY_COMPARE_WITH_TIMEOUT(starts.size(), 7, 4000);
        QVERIFY2(starts.at(6) - starts.at(5) < 1200, qPrintable(QString::number(starts.at(6) - starts.at(5))));
    }

    void refusedStartIsFailed() {
        Home home;
        QVERIFY(home.ok());
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, 50);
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
            100);
        client.connectToService();
        const auto crash = [&] {
            if (!QTest::qWaitFor([&] { return client.connected(); }, 4000))
                return false;
            server.reset();
            return QTest::qWaitFor([&] { return !client.connected(); }, 2000);
        };
        for (int i = 0; i < 4; ++i)
            QVERIFY(crash());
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
            const QJsonObject reply = kivi::ipc::requestSync(QStringLiteral("stop"), {}, &ok, 1000);
            QVERIFY(ok);
            QCOMPARE(reply.value(QStringLiteral("id")).toInt(), 1);
            QCOMPARE(current.count(QStringLiteral("hello")), 0);
            QCOMPARE(current.count(QStringLiteral("shutdown")), 0);
            QCOMPARE(current.count(QStringLiteral("stop")), 1);
        }

        Started old;
        QVERIFY2(old.start(QStringLiteral("kivi"), stateBody("idle"), false), qPrintable(old.process.errorString()));
        bool ok = false;
        const QJsonObject stopped = kivi::ipc::requestSync(QStringLiteral("stop"), {}, &ok, 1000);
        QVERIFY(ok);
        QCOMPARE(stopped.value(QStringLiteral("id")).toInt(), 1);
        QTest::qWait(300);
        QVERIFY(old.alive());
        old.stop();
    }

    void requestSyncSkipsEventsAndReportsSilence() {
        Home home;
        QVERIFY(home.ok());
        bool ok = true;
        QJsonObject missing = kivi::ipc::requestSync(QStringLiteral("status"), {}, &ok, 200);
        QVERIFY(!ok);
        QCOMPARE(missing.value(QStringLiteral("error")).toString(), kNotRunning);

        {
            QLocalServer mute;
            QVERIFY(mute.listen(home.path));
            QObject::connect(&mute, &QLocalServer::newConnection, &mute, [&mute] {
                while (mute.nextPendingConnection()) {
                }
            });
            ok = true;
            missing = kivi::ipc::requestSync(QStringLiteral("status"), {}, &ok, 200);
            QVERIFY(!ok);
            QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("Kivi did not answer."));
        }

        Scripted talking;
        QVERIFY(talking.listen(home.path));
        talking.setState(stateBody("listening"));
        ok = false;
        const QJsonObject reply = kivi::ipc::requestSync(QStringLiteral("status"), {}, &ok, 1000);
        QVERIFY(ok);
        QCOMPARE(reply.value(QStringLiteral("id")).toInt(), 1);
        QVERIFY(!reply.contains(QStringLiteral("event")));
    }

    void ensureServiceUsesARunningService() {
        Home home;
        QVERIFY(home.ok());
        auto server = listening(home.path);
        QVERIFY(server);
        const QString pidFile = home.dir.path() + QStringLiteral("/daemon.pid");
        ScopedEnv pidEnv("KIVI_DAEMON_PIDFILE", pidFile.toUtf8());
        QString error;
        QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
        QVERIFY(error.isEmpty());
        QVERIFY(!QFile::exists(pidFile));
    }

    void ensureServiceStartsAMissingService() {
        Home home;
        QVERIFY(home.ok());
        const QString pidFile = home.dir.path() + QStringLiteral("/daemon.pid");
        ScopedEnv pidEnv("KIVI_DAEMON_PIDFILE", pidFile.toUtf8());
        ScopedEnv listenEnv("KIVI_DAEMON_LISTEN", "1");
        QString error;
        QVERIFY2(kivi::ipc::ensureService(&error), qPrintable(error));
        const qint64 first = pidFrom(pidFile);
        QVERIFY(first > 1);
        error = QStringLiteral("unset");
        QVERIFY(kivi::ipc::ensureService(&error));
        QCOMPARE(pidFrom(pidFile), first);
        stopPid(pidFile);
    }

    void startedServiceDropsTheCallersOutput() {
        Home home;
        QVERIFY(home.ok());
        const QString pidFile = home.dir.path() + QStringLiteral("/daemon.pid");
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

        QByteArray got;
        bool eof = false;
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 1500) {
            pollfd pfd {};
            pfd.fd = fds[0];
            pfd.events = POLLIN;
            const int ready = ::poll(&pfd, 1, 50);
            if (ready <= 0)
                continue;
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
        ::waitpid(child, &status, 0);
        QVERIFY2(eof, qPrintable(QString::fromUtf8(got)));
        QCOMPARE(got, QByteArray("started\n"));
        QTRY_VERIFY_WITH_TIMEOUT(pidFrom(pidFile) > 1, 2000);
        const qint64 pid = pidFrom(pidFile);
        const auto fdTarget = [pid](int fd) {
            return QFileInfo(QStringLiteral("/proc/%1/fd/%2").arg(pid).arg(fd)).symLinkTarget();
        };
        QTRY_COMPARE_WITH_TIMEOUT(fdTarget(0), QStringLiteral("/dev/null"), 2000);
        QCOMPARE(fdTarget(1), QStringLiteral("/dev/null"));
        QCOMPARE(fdTarget(2), QStringLiteral("/dev/null"));
        stopPid(pidFile);
    }

    void newerWindowReplacesAnIdleOlderService() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.version = QStringLiteral("0.1.0");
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
                replacement->on(QStringLiteral("settings_set"), kivi::ipc::Access::App,
                                [&](const QJsonObject &request, Reply reply) {
                                    settings = request;
                                    reply(true, {}, {});
                                });
                return replacement->listen(home.path);
            },
            40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(QStringLiteral("shutdown")) == 1, 2000);
        QCOMPARE(older.count(QStringLiteral("settings_set")), 0);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QVERIFY(starts >= 1);
        QTRY_VERIFY_WITH_TIMEOUT(!settings.isEmpty(), 1000);
        QCOMPARE(keysOf(settings),
                 QStringList({QStringLiteral("command"), QStringLiteral("id"), QStringLiteral("settings")}));
        QCOMPARE(settings.value(QStringLiteral("settings")).toObject(), (QJsonObject{{QStringLiteral("incognito"), true}}));
        QVERIFY(!client.outdated());
    }

    void newerWindowReplacesAnOlderVersion() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = kivi::ipc::kProtocol;
        older.version = QStringLiteral("0.1.0");
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("idle"));
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                ++starts;
                older.server.close();
                return false;
            },
            40, 100);
        client.connectToService();
        QTRY_COMPARE_WITH_TIMEOUT(older.count(QStringLiteral("shutdown")), 1, 2000);
        QVERIFY(older.count(QStringLiteral("hello")) >= 1);
    }

    void newerWindowWaitsWhileTheOlderServiceIsBusy() {
        Home home;
        QVERIFY(home.ok());
        Scripted older;
        older.protocol = 1;
        older.closeOnShutdown = true;
        QVERIFY(older.listen(home.path));
        older.setState(stateBody("listening"));
        kivi::ipc::Client client;
        QSignalSpy events(&client, &kivi::ipc::Client::event);
        int starts = 0;
        client.keepServiceRunning([&] { ++starts; return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(events.count() >= 1, 2000);
        QCOMPARE(events.first().at(0).toString(), QStringLiteral("state"));
        QCOMPARE(events.first().at(1).toJsonObject().value(QStringLiteral("state")).toObject()
                     .value(QStringLiteral("phase")).toString(),
                 QStringLiteral("listening"));
        QTest::qWait(200);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
        QCOMPARE(starts, 0);

        int refused = 0;
        client.request(QStringLiteral("memory_get"), {}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &) {
                           if (!ok)
                               ++refused;
                       });
        QCOMPARE(refused, 1);
        QCOMPARE(older.count(QStringLiteral("memory_get")), 0);

        older.setState(stateBody("idle", true));
        QTest::qWait(200);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
        older.setState(stateBody("idle", false, true));
        QTest::qWait(200);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
        older.setState(stateBody("idle", false, false, true));
        QTest::qWait(200);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
        older.setState(stateBody("idle"));
        QTRY_COMPARE_WITH_TIMEOUT(older.count(QStringLiteral("shutdown")), 1, 2000);
    }

    void olderWindowSendsNoAppCommands() {
        Home home;
        QVERIFY(home.ok());
        Scripted newer;
        newer.protocol = 3;
        newer.version = QStringLiteral("9.0.0");
        QVERIFY(newer.listen(home.path));
        newer.setState(stateBody("idle"));
        kivi::ipc::Client client;
        QSignalSpy newerSignal(&client, &kivi::ipc::Client::serviceIsNewer);
        int starts = 0;
        client.keepServiceRunning([&] { ++starts; return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.outdated(), 2000);
        QCOMPARE(newerSignal.count(), 1);
        QVERIFY(!client.connected());
        Message error;
        int calls = 0;
        client.request(QStringLiteral("memory_get"), {}, nullptr,
                       [&](bool ok, const QJsonObject &, const Message &got) {
                           ++calls;
                           QVERIFY(!ok);
                           error = got;
                       });
        QCOMPARE(calls, 1);
        QCOMPARE(error.english(), kUpdated);
        QCOMPARE(newer.count(QStringLiteral("memory_get")), 0);
        QCOMPARE(newer.count(QStringLiteral("shutdown")), 0);
        QCOMPARE(starts, 0);
        QTest::qWait(150);
        QCOMPARE(newer.count(QStringLiteral("shutdown")), 0);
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
        kivi::ipc::Client pill(QStringLiteral("pill"));
        pill.keepServiceRunning([&] { ++starts; return false; }, 40, 100);
        pill.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(older.count(QStringLiteral("hello")) >= 1, 2000);
        QTest::qWait(250);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
        QCOMPARE(starts, 0);
        QVERIFY(!pill.connected());
        QVERIFY(!pill.outdated());
    }

    void oldServiceIsSignalledOnlyWhenIdleAndNamedKivi() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY2(peer.start(QStringLiteral("kivi"), stateBody("listening"), false),
                 qPrintable(peer.process.errorString()));
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning([&] { ++starts; return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QTest::qWait(250);
        QVERIFY(peer.alive());
        QCOMPARE(starts, 0);

        QVERIFY(peer.setState(stateBody("idle", true)));
        QTest::qWait(200);
        QVERIFY(peer.alive());
        QVERIFY(peer.setState(stateBody("idle", false, true)));
        QTest::qWait(200);
        QVERIFY(peer.alive());
        QVERIFY(peer.setState(stateBody("idle", false, false, true)));
        QTest::qWait(200);
        QVERIFY(peer.alive());
        QVERIFY(peer.setState(stateBody("idle")));
        QTRY_VERIFY_WITH_TIMEOUT(peer.process.state() == QProcess::NotRunning, 2000);
        QCOMPARE(peer.process.exitStatus(), QProcess::CrashExit);
        QCOMPARE(peer.process.exitCode(), int(SIGTERM));
    }

    void deletedKiviIsStillTheSameProgram() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY(peer.start(QStringLiteral("kivi"), stateBody("listening"), false));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QVERIFY(QFile::remove(peer.exe));
        QVERIFY(peer.setState(stateBody("idle")));
        QTRY_VERIFY_WITH_TIMEOUT(peer.process.state() == QProcess::NotRunning, 2000);
        QCOMPARE(peer.process.exitStatus(), QProcess::CrashExit);
        QCOMPARE(peer.process.exitCode(), int(SIGTERM));
    }

    void oldServiceNotNamedKiviIsLeftRunning() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY2(peer.start(QStringLiteral("old-service"), stateBody("idle"), false),
                 qPrintable(peer.process.errorString()));
        kivi::ipc::Client client;
        int starts = 0;
        client.keepServiceRunning([&] { ++starts; return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(peer.sawHello).size() > 0, 2000);
        QTest::qWait(400);
        QVERIFY(peer.alive());
        QCOMPARE(starts, 0);
        peer.stop();
    }

    void oldServiceIsSignalledOnlyOnce() {
        Home home;
        QVERIFY(home.ok());
        Started peer;
        QVERIFY(peer.start(QStringLiteral("kivi"), stateBody("idle"), true));
        kivi::ipc::Client client;
        client.keepServiceRunning([] { return false; }, 40, 100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(peer.terms() >= 1, 2000);
        QVERIFY(peer.setState(stateBody("idle")));
        QTest::qWait(400);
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
        QTRY_VERIFY_WITH_TIMEOUT(older.count(QStringLiteral("hello")) >= 1, 2000);
        QTest::qWait(200);
        QCOMPARE(older.count(QStringLiteral("shutdown")), 0);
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
    app.setApplicationVersion(QStringLiteral("0.2.0"));
    IpcLinkTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "ipc_link_tests.moc"
