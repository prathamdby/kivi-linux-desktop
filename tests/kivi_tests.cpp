#include <QAccessible>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMutex>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QLibrary>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QWaitCondition>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtEndian>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#include "api.h"
#include "audio.h"
#include "auth.h"
#include "backend.h"
#include "clipboard.h"
#include "control.h"
#include "cues.h"
#include "daemon.h"
#include "deletion.h"
#include "dictation.h"
#include "edit.h"
#include "history.h"
#include "memory.h"
#include "retainedaudio.h"
#include "securestore.h"
#include "muffle_dsp.h"
#include "pill.h"
#include "playback.h"
#include "platform.h"
#include "privacy.h"
#include "protocol.h"
#include "screencontext.h"
#include "settings.h"
#include "styles.h"
#include "theme.h"
#include "translator.h"
#include "usage.h"
#include "voicetrigger.h"

struct AtspiRef {
    QString service;
    QDBusObjectPath path;
};
Q_DECLARE_METATYPE(AtspiRef)

QDBusArgument &operator<<(QDBusArgument &argument, const AtspiRef &ref) {
    argument.beginStructure();
    argument << ref.service << ref.path;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiRef &ref) {
    argument.beginStructure();
    argument >> ref.service >> ref.path;
    argument.endStructure();
    return argument;
}

struct AtspiRefList {
    QList<AtspiRef> refs;
};
Q_DECLARE_METATYPE(AtspiRefList)

QDBusArgument &operator<<(QDBusArgument &argument, const AtspiRefList &list) {
    argument.beginArray(QMetaType::fromType<AtspiRef>());
    for (const AtspiRef &ref : list.refs)
        argument << ref;
    argument.endArray();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiRefList &list) {
    argument.beginArray();
    while (!argument.atEnd()) {
        AtspiRef ref;
        argument >> ref;
        list.refs.append(ref);
    }
    argument.endArray();
    return argument;
}

struct AtspiStates {
    QList<uint> values;
};
Q_DECLARE_METATYPE(AtspiStates)

QDBusArgument &operator<<(QDBusArgument &argument, const AtspiStates &states) {
    argument.beginArray(QMetaType::fromType<uint>());
    for (uint state : states.values)
        argument << state;
    argument.endArray();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiStates &states) {
    argument.beginArray();
    while (!argument.atEnd()) {
        uint state = 0;
        argument >> state;
        states.values.append(state);
    }
    argument.endArray();
    return argument;
}

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

bool writeExecutable(const QString &path, const QByteArray &contents) {
    return write(path, contents)
           && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

QByteArray fakeWlPaste(const QString &clipboardFile, const QByteArray &types = "text/plain;charset=utf-8") {
    const QByteArray file = "'" + clipboardFile.toUtf8() + "'";
    return "#!/bin/bash\ntypes='" + types + "'\n"
           "if [ \"$1\" = \"--list-types\" ]; then\n"
           "  if [ -f " + file + " ]; then echo \"$types\"; fi\n"
           "  exit 0\nfi\n"
           "args=\"$*\"\n"
           "type=$(grep -x 'text/plain;charset=utf-8' <<<\"$types\" || head -n 1 <<<\"$types\")\n"
           "[[ $args == *'--type '* ]] && type=${args##*--type }\n"
           "if [[ $type == text/html ]]; then printf '<b>rich</b>'; else cat " + file + " 2>/dev/null || exit 0; fi\n"
           "if [[ $type == text/* && $args != *--no-newline* ]]; then echo; fi\n";
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

double contrastRatio(const QColor &a, const QColor &b) {
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
               + 0.0722 * linear(color.blueF());
    };
    const double left = luminance(a);
    const double right = luminance(b);
    return (qMax(left, right) + 0.05) / (qMin(left, right) + 0.05);
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// What wtype gets to press Return alone.
QString returnKeyArgs() {
    QStringList args;
    for (int placeholder = 0x2460; placeholder <= 0x247a; ++placeholder)
        args << QStringLiteral("-p U%1").arg(placeholder, 0, 16);
    args << QStringLiteral("-k Return -p VoidSymbol");
    return args.join(' ');
}

class FakeJsonServer : public QObject {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QMap<QByteArray, QByteArray> headers;
        QByteArray body;
    };
    struct Response {
        int status = 200;
        QByteArray body = "{}";
    };

    FakeJsonServer() {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                auto done = std::make_shared<bool>(false);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, done] {
                    if (*done)
                        return;
                    buffer->append(socket->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
                    if (lines.isEmpty())
                        return;
                    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
                    if (requestLine.size() < 2)
                        return;
                    Request request;
                    request.method = requestLine.at(0);
                    request.path = requestLine.at(1);
                    int contentLength = 0;
                    for (int i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines.at(i).trimmed();
                        const int colon = line.indexOf(':');
                        if (colon <= 0)
                            continue;
                        const QByteArray key = line.left(colon).trimmed().toLower();
                        const QByteArray value = line.mid(colon + 1).trimmed();
                        request.headers.insert(key, value);
                        if (key == "content-length")
                            contentLength = value.toInt();
                    }
                    const int bodyStart = headerEnd + 4;
                    if (buffer->size() < bodyStart + contentLength)
                        return;
                    request.body = buffer->mid(bodyStart, contentLength);
                    *done = true;
                    requests.append(request);
                    const Response response = respond ? respond(request) : Response();
                    QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status)
                                     + (response.status >= 200 && response.status < 300 ? " OK" : " Error")
                                     + "\r\nContent-Type: application/json\r\nContent-Length: "
                                     + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n"
                                     + response.body;
                    socket->write(raw);
                    socket->flush();
                    socket->disconnectFromHost();
                    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                });
            }
        });
    }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort())); }

    QTcpServer m_server;
    QList<Request> requests;
    std::function<Response(const Request &)> respond;
};

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

QQuickWindow *loadMain(QQmlApplicationEngine &engine, Translator &translator, Theme &theme, Backend &backend) {
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    return engine.rootObjects().isEmpty() ? nullptr
                                          : qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
}

class ScopedEnv {
public:
    explicit ScopedEnv(const char *name, const QByteArray &value) : m_name(name) {
        m_had = qEnvironmentVariableIsSet(name);
        m_old = qgetenv(name);
        qputenv(name, value);
    }
    ~ScopedEnv() {
        if (m_had)
            qputenv(m_name.constData(), m_old);
        else
            qunsetenv(m_name.constData());
    }

private:
    QByteArray m_name;
    QByteArray m_old;
    bool m_had = false;
};

// A private, signed-out profile for a window and the service it starts.
struct ServiceProfile {
    QTemporaryDir dir;
    ScopedEnv config{"KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()};
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()};
    ScopedEnv runtime{"KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()};
    ScopedEnv socket{"KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};
};

class FakeAudioCapture : public AudioCapture {
public:
    using AudioCapture::AudioCapture;
    void start(const QString &) override {
        started = true;
        stopped = false;
    }
    void stop() override { stopped = true; }
    void feed(const QByteArray &pcm) { emit chunk(pcm); }
    bool started = false;
    bool stopped = false;
};

class MockAtspi : public QDBusVirtualObject {
public:
    void setAddress(const QString &value) {
        QMutexLocker locker(&m_mutex);
        m_address = value;
    }
    void setFocusedRole(const QString &role) {
        QMutexLocker locker(&m_mutex);
        m_focusedRole = role;
    }
    void setFocused(bool value) {
        QMutexLocker locker(&m_mutex);
        m_focused = value;
    }

    QString introspect(const QString &) const override { return QString(); }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        QMutexLocker locker(&m_mutex);
        const QString path = message.path();
        if (message.interface() == QLatin1String("org.a11y.Bus")
            && message.member() == QLatin1String("GetAddress")) {
            QDBusMessage reply = message.createReply();
            reply << m_address;
            connection.send(reply);
            return true;
        }
        if (message.interface() == QLatin1String("org.a11y.atspi.Accessible")) {
            if (message.member() == QLatin1String("GetChildren")) {
                QStringList children;
                if (path.endsWith(QStringLiteral("/root")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/app");
                else if (path.endsWith(QStringLiteral("/app")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/window");
                else if (path.endsWith(QStringLiteral("/window")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/field");
                QDBusMessage reply = message.createReply();
                AtspiRefList refs;
                for (const QString &child : children)
                    refs.refs.append(
                        AtspiRef{QStringLiteral("org.a11y.atspi.Registry"), QDBusObjectPath(child)});
                reply << QVariant::fromValue(refs);
                connection.send(reply);
                return true;
            }
            if (message.member() == QLatin1String("GetRoleName")) {
                QString role = QStringLiteral("frame");
                if (path.endsWith(QStringLiteral("/app")))
                    role = QStringLiteral("application");
                else if (path.endsWith(QStringLiteral("/field")))
                    role = m_focusedRole;
                else if (path.endsWith(QStringLiteral("/root")))
                    role = QStringLiteral("desktop frame");
                QDBusMessage reply = message.createReply();
                reply << role;
                connection.send(reply);
                return true;
            }
            if (message.member() == QLatin1String("GetState")) {
                QDBusMessage reply = message.createReply();
                AtspiStates states;
                if (path.endsWith(QStringLiteral("/field")) && m_focused)
                    states.values.append(1u << 12);
                reply << QVariant::fromValue(states);
                connection.send(reply);
                return true;
            }
        }
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")
            && message.member() == QLatin1String("Get")) {
            const QVariantList arguments = message.arguments();
            const QString property = arguments.size() > 1 ? arguments.at(1).toString() : QString();
            QString value;
            if (property == QLatin1String("Name")) {
                if (path.endsWith(QStringLiteral("/app")))
                    value = m_appName;
                else if (path.endsWith(QStringLiteral("/window")))
                    value = m_windowTitle;
                else if (path.endsWith(QStringLiteral("/field")))
                    value = QStringLiteral("Field");
                else
                    value = QStringLiteral("Desktop");
            }
            QDBusMessage reply = message.createReply();
            reply << QVariant::fromValue(QDBusVariant(value));
            connection.send(reply);
            return true;
        }
        return false;
    }

private:
    mutable QMutex m_mutex;
    QString m_address;
    QString m_appName = QStringLiteral("firefox");
    QString m_windowTitle = QStringLiteral("Chat");
    QString m_focusedRole = QStringLiteral("text");
    bool m_focused = true;
};

class MockAtspiThread : public QThread {
public:
    void run() override {
        QDBusConnection bus = QDBusConnection::connectToBus(address, connectionName);
        bool good = bus.isConnected();
        QString failure;
        if (!good) {
            failure = QStringLiteral("could not connect mock bus thread");
        } else if (!bus.registerService(QStringLiteral("org.a11y.Bus"))
                   || !bus.registerService(QStringLiteral("org.a11y.atspi.Registry"))
                   || !bus.registerVirtualObject(QStringLiteral("/"), mock, QDBusConnection::SubPath)) {
            good = false;
            failure = QStringLiteral("could not register mock AT-SPI objects");
        }
        {
            QMutexLocker locker(&mutex);
            ok = good;
            ready = true;
            error = failure;
            changed.wakeAll();
        }
        if (good)
            exec();
        bus.unregisterObject(QStringLiteral("/"));
        QDBusConnection::disconnectFromBus(connectionName);
    }

    QString address;
    QString connectionName;
    MockAtspi *mock = nullptr;
    QMutex mutex;
    QWaitCondition changed;
    bool ready = false;
    bool ok = false;
    QString error;
};

class MockAtspiBus {
public:
    bool start(QString *error = nullptr) {
        m_daemon.start(QStringLiteral("dbus-daemon"),
                       {QStringLiteral("--session"), QStringLiteral("--print-address=1"),
                        QStringLiteral("--nofork")});
        if (!m_daemon.waitForStarted(2000)) {
            if (error)
                *error = QStringLiteral("dbus-daemon did not start");
            return false;
        }
        QElapsedTimer timer;
        timer.start();
        while (!m_daemon.canReadLine() && timer.elapsed() < 2000)
            m_daemon.waitForReadyRead(50);
        if (!m_daemon.canReadLine()) {
            if (error)
                *error = QStringLiteral("dbus-daemon did not print an address");
            return false;
        }
        m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
        if (m_address.isEmpty()) {
            if (error)
                *error = QStringLiteral("dbus-daemon returned an empty address");
            return false;
        }
        qDBusRegisterMetaType<AtspiRef>();
        qDBusRegisterMetaType<AtspiRefList>();
        qDBusRegisterMetaType<AtspiStates>();
        m_connectionName = QStringLiteral("kivi-test-atspi-%1").arg(reinterpret_cast<quintptr>(this));
        mock.setAddress(m_address);
        mock.moveToThread(&m_thread);
        m_thread.address = m_address;
        m_thread.connectionName = m_connectionName;
        m_thread.mock = &mock;
        m_thread.start();
        QMutexLocker locker(&m_thread.mutex);
        while (!m_thread.ready && timer.elapsed() < 3000)
            m_thread.changed.wait(&m_thread.mutex, 50);
        if (!m_thread.ok) {
            const QString failure = m_thread.error;
            locker.unlock();
            if (error)
                *error = failure.isEmpty() ? QStringLiteral("mock AT-SPI bus did not start") : failure;
            return false;
        }
        return true;
    }

    QString address() const { return m_address; }

    ~MockAtspiBus() {
        if (m_thread.isRunning()) {
            m_thread.quit();
            if (!m_thread.wait(2000))
                m_thread.terminate();
        }
        if (m_daemon.state() != QProcess::NotRunning) {
            m_daemon.terminate();
            if (!m_daemon.waitForFinished(500))
                m_daemon.kill();
            m_daemon.waitForFinished(200);
        }
    }

    MockAtspi mock;

private:
    QProcess m_daemon;
    QString m_address;
    QString m_connectionName;
    MockAtspiThread m_thread;
};

bool writeDemoSession(const QString &dataDir, const QString &orgId = QStringLiteral("org-1"),
                      const QString &workspaceId = QStringLiteral("workspace-1"),
                      int expiresInSecs = 3600) {
    if (!QDir().mkpath(dataDir))
        return false;
    const QString expires =
        QDateTime::currentDateTimeUtc().addSecs(expiresInSecs).toString(Qt::ISODateWithMs);
    QJsonObject session{
        {QStringLiteral("sessionToken"), QStringLiteral("session-token")},
        {QStringLiteral("orgJwt"), QStringLiteral("org-jwt")},
        {QStringLiteral("orgJwtExpires"), expires},
        {QStringLiteral("email"), QStringLiteral("demo@example.com")},
        {QStringLiteral("name"), QStringLiteral("Demo User")},
        {QStringLiteral("userId"), QStringLiteral("user-1")},
    };
    if (!orgId.isEmpty())
        session.insert(QStringLiteral("orgId"), orgId);
    if (!workspaceId.isEmpty())
        session.insert(QStringLiteral("workspaceId"), workspaceId);
    return write(dataDir + "/session.json", QJsonDocument(session).toJson(QJsonDocument::Compact));
}

bool writeFakeDesktopTools(const QString &bin, const QString &dir) {
    if (!QDir().mkpath(bin))
        return false;
    const QString hyprFile = dir + "/activewindow.json";
    if (!write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"))
        return false;
    return writeExecutable(bin + "/hyprctl", "#!/bin/bash\ncat '" + hyprFile.toUtf8() + "'\n")
           && writeExecutable(bin + "/wl-paste", "#!/bin/bash\nexit 0\n")
           && writeExecutable(bin + "/wl-copy", "#!/bin/bash\ncat >/dev/null\nexit 0\n")
           && writeExecutable(bin + "/wtype", "#!/bin/bash\nexit 0\n");
}

class FakeDictationServer : public QObject {
public:
    explicit FakeDictationServer(const QString &name) : m_server(name, QWebSocketServer::NonSecureMode) {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QWebSocketServer::newConnection, this, [this] {
            QWebSocket *ws = m_server.nextPendingConnection();
            client = ws;
            connect(ws, &QWebSocket::disconnected, this, [this, ws] {
                if (client == ws)
                    client = nullptr;
            });
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-test\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            connect(ws, &QWebSocket::textMessageReceived, this, [this, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    sawContext = true;
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-test\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    if (finalFor) {
                        ws->sendTextMessage(QString::fromUtf8(
                            QJsonDocument(finalFor(object)).toJson(QJsonDocument::Compact)));
                    }
                }
            });
        });
    }

    QString wsUrl() const {
        return QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(m_server.serverPort());
    }

    QWebSocketServer m_server;
    QWebSocket *client = nullptr;
    bool sawContext = false;
    std::function<QJsonObject(const QJsonObject &)> finalFor;
};

// Stands in for every *.sarvam.ai host: an HTTPS CONNECT proxy with a throwaway
// certificate, so tests never reach the real service.
class FakeSarvam : public QTcpServer {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QByteArray body;
    };
    struct Response {
        int status = 200;
        QByteArray body = "{}";
        int delayMs = 0;
        bool hold = false;
    };

    class ProxyFactory : public QNetworkProxyFactory {
    public:
        explicit ProxyFactory(quint16 port) : m_port(port) {}
        QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery &query) override {
            if (query.peerHostName().endsWith(QStringLiteral("sarvam.ai")))
                return {QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), m_port)};
            return {QNetworkProxy(QNetworkProxy::NoProxy)};
        }

    private:
        quint16 m_port;
    };

    bool start(const QString &dir) {
        if (!QDir().mkpath(dir))
            return false;
        QProcess openssl;
        openssl.start(QStringLiteral("openssl"),
                      {"req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=kivi-test",
                       "-addext", "subjectAltName=DNS:auth.sarvam.ai,DNS:login.sarvam.ai,DNS:kivi.sarvam.ai",
                       "-keyout", dir + "/key.pem", "-out", dir + "/cert.pem"});
        if (!openssl.waitForFinished(20000) || openssl.exitCode() != 0)
            return false;
        QFile certFile(dir + "/cert.pem");
        QFile keyFile(dir + "/key.pem");
        if (!certFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly))
            return false;
        m_certificate = QSslCertificate(certFile.readAll());
        m_key = QSslKey(keyFile.readAll(), QSsl::Rsa);
        if (!listen(QHostAddress::LocalHost, 0))
            return false;
        m_previous = QSslConfiguration::defaultConfiguration();
        QSslConfiguration trusting = m_previous;
        trusting.addCaCertificate(m_certificate);
        QSslConfiguration::setDefaultConfiguration(trusting);
        QNetworkProxyFactory::setApplicationProxyFactory(new ProxyFactory(serverPort()));
        m_installed = true;
        return true;
    }

    ~FakeSarvam() override {
        if (!m_installed)
            return;
        QNetworkProxyFactory::setApplicationProxyFactory(nullptr);
        QSslConfiguration::setDefaultConfiguration(m_previous);
    }

    int count(const QByteArray &pathPrefix, const QByteArray &method = "") const {
        int found = 0;
        for (const Request &request : requests)
            if (request.path.startsWith(pathPrefix) && (method.isEmpty() || request.method == method))
                ++found;
        return found;
    }

    void release() {
        for (const auto &send : std::exchange(held, {}))
            send();
    }

    QList<Request> requests;
    std::function<Response(const Request &)> respond;
    QList<std::function<void()>> held;

protected:
    void incomingConnection(qintptr descriptor) override {
        auto *socket = new QSslSocket(this);
        socket->setSocketDescriptor(descriptor);
        auto buffer = std::make_shared<QByteArray>();
        auto answered = std::make_shared<bool>(false);
        connect(socket, &QSslSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QSslSocket::readyRead, socket, [this, socket, buffer, answered] {
            if (*answered)
                return;
            buffer->append(socket->readAll());
            const int headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
            const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
            if (requestLine.size() < 2)
                return;
            if (requestLine.at(0) == "CONNECT") {
                buffer->clear();
                socket->write("HTTP/1.1 200 Connection established\r\n\r\n");
                socket->flush();
                socket->setLocalCertificate(m_certificate);
                socket->setPrivateKey(m_key);
                socket->startServerEncryption();
                return;
            }
            int length = 0;
            for (const QByteArray &line : lines)
                if (line.toLower().startsWith("content-length:"))
                    length = line.mid(15).trimmed().toInt();
            if (buffer->size() < headerEnd + 4 + length)
                return;
            *answered = true;
            const Request request{requestLine.at(0), requestLine.at(1), buffer->mid(headerEnd + 4, length)};
            requests.append(request);
            const Response response = respond ? respond(request) : Response();
            const QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status)
                                   + " Status\r\nContent-Type: application/json\r\nContent-Length: "
                                   + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n"
                                   + response.body;
            const auto send = [socket, raw] {
                socket->write(raw);
                socket->disconnectFromHost();
            };
            if (response.hold)
                held.append(send);
            else
                QTimer::singleShot(response.delayMs, socket, send);
        });
    }

private:
    QSslCertificate m_certificate;
    QSslKey m_key;
    QSslConfiguration m_previous;
    bool m_installed = false;
};

QByteArray compactJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QString fakeOrgJwt(const QJsonObject &claims) {
    return QStringLiteral("e30.%1.x").arg(QString::fromLatin1(
        compactJson(claims).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
}

QJsonObject finalMessage(const QString &text, bool degraded = false) {
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("final")},
        {QStringLiteral("formatted_text"), text},
        {QStringLiteral("raw_transcript"), text.toLower()},
        {QStringLiteral("formatting_degraded"), degraded},
        {QStringLiteral("output_suspect"), false},
        {QStringLiteral("resolved_persona"), QStringLiteral("developer")},
        {QStringLiteral("resolved_preset"), QStringLiteral("formal")},
    };
}

// Makes the fake desktop hand out a selection when edit mode copies it.
bool writeFakeSelection(const QString &dir) {
    const QByteArray clipboard = "'" + (dir + "/clipboard").toUtf8() + "'";
    return writeExecutable(dir + "/bin/wtype", "#!/bin/bash\necho 'selected words' >" + clipboard + "\n")
           && writeExecutable(dir + "/bin/wl-paste", "#!/bin/bash\ncat " + clipboard + " 2>/dev/null\nexit 0\n")
           && writeExecutable(dir + "/bin/wl-copy", "#!/bin/bash\ncat >" + clipboard + "\n");
}

// Every token mint takes a while and expires inside the refresh margin, so
// each take stays connecting until the next mint answers.
FakeSarvam::Response slowJwtMint(const FakeSarvam::Request &request) {
    if (request.path != "/api/v2/auth/jwt")
        return FakeSarvam::Response();
    const QString expires = QDateTime::currentDateTimeUtc().addSecs(30).toString(Qt::ISODateWithMs);
    return FakeSarvam::Response{200, compactJson({{"token", "org-jwt"}, {"expires_at", expires}}), 700};
}

// A daemon in a private profile with fake desktop tools, a fake dictation
// service, and FakeSarvam in front of every HTTP call.
class DaemonHarness {
public:
    DaemonHarness()
        : m_config("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()),
          m_data("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()),
          m_runtime("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()),
          m_socket("KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()),
          m_secrets("KIVI_DISABLE_SECRET_SERVICE", "1"),
          m_path("PATH", (dir.path() + "/bin:" + qEnvironmentVariable("PATH")).toUtf8()) {}

    ~DaemonHarness() { daemon.reset(); }

    bool start() {
        if (!writeFakeDesktopTools(dir.path() + "/bin", dir.path()) || !sarvam.start(dir.path() + "/tls"))
            return false;
        return restart();
    }

    bool restart() {
        daemon.reset();
        daemon = std::make_unique<KiviDaemon>();
        daemon->setDictationSessionFactory([this](const DictationConfig &config, QObject *parent) {
            DictationConfig copy = config;
            copy.wsUrl = service.wsUrl();
            return new DictationSession(copy, &capture, parent);
        });
        return daemon->listen();
    }

    bool call(const QString &command, const QJsonObject &args = {}, QJsonObject *response = nullptr) {
        bool ok = false;
        const QJsonObject reply = KiviControl::requestSync(command, args, &ok, 4000);
        if (response)
            *response = reply;
        return ok;
    }

    QJsonObject state() {
        QJsonObject response;
        call(QStringLiteral("status"), {}, &response);
        return response.value(QStringLiteral("result")).toObject();
    }

    QJsonArray history() {
        QJsonObject response;
        call(QStringLiteral("history_list"), {}, &response);
        return response.value(QStringLiteral("result")).toObject().value(QStringLiteral("items")).toArray();
    }

    bool quietSettings(bool retainAudio) {
        return call(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"),
                      QJsonObject{{QStringLiteral("autoPaste"), false},
                                  {QStringLiteral("sounds"), false},
                                  {QStringLiteral("incognito"), false},
                                  {QStringLiteral("clipboardHistory"), false},
                                  {QStringLiteral("retainFailedTakeAudio"), retainAudio},
                                  {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
                                  {QStringLiteral("stylePreset"), QString()}}}});
    }

    bool dictate() {
        service.sawContext = false;
        if (!call(QStringLiteral("start"))
            || !QTest::qWaitFor([this] { return service.client && service.sawContext; }, 4000))
            return false;
        capture.feed(QByteArray(Kivi::kFrameBytes, 'a'));
        return call(QStringLiteral("stop")) && QTest::qWaitFor([this] {
            const QJsonObject now = state();
            return now.value(QStringLiteral("phase")).toString() == QLatin1String("idle")
                   && !now.value(QStringLiteral("lastText")).toString().isEmpty();
        }, 4000);
    }

    QTemporaryDir dir;
    FakeSarvam sarvam;
    FakeDictationServer service{QStringLiteral("kivi-harness")};
    FakeAudioCapture capture;
    std::unique_ptr<KiviDaemon> daemon;

private:
    ScopedEnv m_config, m_data, m_runtime, m_socket, m_secrets, m_path;
};

// Main.qml bound to the running daemon.
struct AppWindow {
    explicit AppWindow(const QString &dir) : translator(dir + "/language"), theme(dir + "/theme") {
        QCoreApplication::installTranslator(&translator);
        backend.connectToDaemon();
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    }
    ~AppWindow() {
        if (window) {
            window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
            QTest::qWait(100);
        }
        QCoreApplication::removeTranslator(&translator);
    }
    bool open() {
        if (!QTest::qWaitFor([this] { return backend.connected(); }, 2000))
            return false;
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    Translator translator;
    Theme theme;
    Backend backend;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

} // namespace

class KiviTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void addressedTakeFramesAndManifest() {
        const QUuid id = QUuid::fromString(QStringLiteral("12345678-1234-5678-9abc-def012345678"));
        Kivi::AddressedTake take(id);
        QCOMPARE(take.takeIdText(), QStringLiteral("12345678-1234-5678-9abc-def012345678"));
        QCOMPARE(take.nextSocketGeneration(), quint32(1));

        const QList<Kivi::AddressedTake::Chunk> chunks = take.append(QByteArray(700, 'a'));
        QCOMPARE(chunks.size(), 1);
        QCOMPARE(chunks[0].firstSequence, quint64(0));
        QCOMPARE(chunks[0].pcm.size(), Kivi::kFrameBytes);
        QCOMPARE(take.frameCount(), qint64(1));

        const QList<Kivi::AddressedTake::Chunk> rest = take.finish();
        QCOMPARE(rest.size(), 1);
        QCOMPARE(rest[0].firstSequence, quint64(1));
        QCOMPARE(rest[0].pcm.size(), Kivi::kFrameBytes);
        QCOMPARE(rest[0].pcm.left(60), QByteArray(60, 'a'));
        QCOMPARE(rest[0].pcm.mid(60), QByteArray(Kivi::kFrameBytes - 60, '\0'));
        QCOMPARE(take.frameCount(), qint64(2));
        QVERIFY(take.isFinished());

        const QByteArray pcm = chunks[0].pcm + rest[0].pcm;
        QCOMPARE(take.pcmSha256(), QCryptographicHash::hash(pcm, QCryptographicHash::Sha256).toHex());

        const QJsonObject manifest = take.manifest(3);
        QCOMPARE(manifest.value(QStringLiteral("socket_generation")).toInt(), 3);
        QCOMPARE(manifest.value(QStringLiteral("final_frame_sequence")).toInt(), 1);
        QCOMPARE(manifest.value(QStringLiteral("frame_count")).toInt(), 2);
        QCOMPARE(manifest.value(QStringLiteral("pcm_byte_count")).toInt(), 1280);
        QCOMPARE(manifest.value(QStringLiteral("sample_rate_hz")).toInt(), 16000);
        QCOMPARE(manifest.value(QStringLiteral("channels")).toInt(), 1);
        QCOMPARE(manifest.value(QStringLiteral("bits_per_sample")).toInt(), 16);
        QCOMPARE(manifest.value(QStringLiteral("pcm_sha256")).toString(), QString::fromLatin1(take.pcmSha256()));

        Kivi::AddressedTake empty(id);
        QVERIFY(empty.append(QByteArray()).isEmpty());
        const QList<Kivi::AddressedTake::Chunk> padded = empty.finish();
        QCOMPARE(padded.size(), 1);
        QCOMPARE(padded[0].firstSequence, quint64(0));
        QCOMPARE(padded[0].pcm, QByteArray(Kivi::kFrameBytes, '\0'));
        QCOMPARE(empty.frameCount(), qint64(1));
    }

    void kaf1Packets() {
        const QUuid id = QUuid::fromString(QStringLiteral("12345678-1234-5678-9abc-def012345678"));
        QByteArray pcm(300 * Kivi::kFrameBytes, '\0');
        for (int frame = 0; frame < 300; ++frame)
            pcm[frame * Kivi::kFrameBytes] = static_cast<char>(frame % 251);

        const QList<QByteArray> packets = Kivi::buildKaf1Packets(id, 2, 7, pcm);
        QCOMPARE(packets.size(), 2);
        auto checkPacket = [&](int index, int frameOffset, int frames) {
            const QByteArray &packet = packets[index];
            QCOMPARE(packet.size(), 34 + frames * Kivi::kFrameBytes);
            QCOMPARE(packet.left(4), QByteArray("KAF1"));
            QCOMPARE(packet.mid(4, 16), id.toRfc4122());
            QCOMPARE(qFromBigEndian<quint32>(packet.constData() + 20), quint32(2));
            QCOMPARE(qFromBigEndian<quint64>(packet.constData() + 24), quint64(7 + frameOffset));
            QCOMPARE(qFromBigEndian<quint16>(packet.constData() + 32), quint16(frames));
            QCOMPARE(packet.mid(34), pcm.mid(frameOffset * Kivi::kFrameBytes, frames * Kivi::kFrameBytes));
        };
        checkPacket(0, 0, 256);
        checkPacket(1, 256, 44);
        QVERIFY(Kivi::buildKaf1Packets(id, 1, 0, QByteArray(1, 'x')).isEmpty());
    }

    void wireJson() {
        Kivi::ContextInfo info;
        info.sessionId = QStringLiteral("session-1");
        info.clientTakeId = QStringLiteral("take-1");
        info.traceId = QStringLiteral("0123456789abcdef0123456789abcdef");
        info.languageHint = QStringLiteral("hi-IN");
        info.stylePreset = QStringLiteral("casual");
        info.appName = QStringLiteral("Slack");
        info.appClass = QStringLiteral("slack");
        info.windowTitle = QStringLiteral("#general");
        info.incognito = false;
        info.addressed = true;
        info.socketGeneration = 1;
        info.idleTimeoutSecs = 180;
        const QJsonObject context = Kivi::buildContextJson(info);
        QCOMPARE(context.value(QStringLiteral("type")).toString(), QStringLiteral("context"));
        QCOMPARE(context.value(QStringLiteral("transcription_mode")).toString(), QStringLiteral("codemix"));
        QCOMPARE(context.value(QStringLiteral("formatting_enabled")).toBool(), true);
        QCOMPARE(context.value(QStringLiteral("session_id")).toString(), QStringLiteral("session-1"));
        QCOMPARE(context.value(QStringLiteral("client_capabilities")).toObject().value(QStringLiteral("spoken_shortcuts_v1")).toBool(), true);
        QCOMPARE(context.value(QStringLiteral("client_capabilities")).toObject().value(QStringLiteral("addressed_pcm_v1")).toBool(), true);
        QCOMPARE(context.value(QStringLiteral("audio_protocol")).toString(), QStringLiteral("addressed_pcm_v1"));
        QCOMPARE(context.value(QStringLiteral("socket_generation")).toInt(), 1);
        QCOMPARE(context.value(QStringLiteral("language_hint")).toString(), QStringLiteral("hi-IN"));
        QCOMPARE(context.value(QStringLiteral("general_app_style_preset")).toString(), QStringLiteral("casual"));
        QCOMPARE(context.value(QStringLiteral("app_context")).toObject().value(QStringLiteral("app_name")).toString(), QStringLiteral("Slack"));
        QCOMPARE(context.value(QStringLiteral("frontmost_app")).toString(), QStringLiteral("Slack"));
        QVERIFY(context.value(QStringLiteral("traceparent")).toString().startsWith(QStringLiteral("00-0123456789abcdef0123456789abcdef-")));
        Kivi::ContextInfo editInfo = info;
        editInfo.formattingEnabled = false;
        QCOMPARE(Kivi::buildContextJson(editInfo).value(QStringLiteral("formatting_enabled")).toBool(), false);

        const QJsonObject manifest{{QStringLiteral("frame_count"), 2}};
        const QJsonObject eos = Kivi::buildEndOfSpeechJson(QStringLiteral("trace"), QStringLiteral("formal"),
                                                          QStringLiteral("en-IN"), manifest, true);
        QCOMPARE(eos.value(QStringLiteral("type")).toString(), QStringLiteral("end_of_speech"));
        QCOMPARE(eos.value(QStringLiteral("evidence_capture_enabled")), QJsonValue(false));
        QCOMPARE(eos.value(QStringLiteral("audio_manifest")).toObject().value(QStringLiteral("frame_count")).toInt(), 2);

        const Kivi::ServerMessage ack = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("ack")},
            {QStringLiteral("session_id"), QStringLiteral("srv")},
            {QStringLiteral("audio_protocols"), QJsonArray{QStringLiteral("addressed_pcm_v1")}},
        });
        QVERIFY(ack.kind == Kivi::ServerMessage::Kind::Ack);
        QVERIFY(ack.audioProtocols.contains(QStringLiteral("addressed_pcm_v1")));

        const Kivi::ServerMessage ready = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("ready")},
            {QStringLiteral("audio_protocol"), QStringLiteral("addressed_pcm_v1")},
            {QStringLiteral("socket_generation"), 1},
            {QStringLiteral("replay_from_sequence"), 0},
        });
        QVERIFY(ready.kind == Kivi::ServerMessage::Kind::Ready);
        QCOMPARE(ready.socketGeneration, quint32(1));

        const Kivi::ServerMessage complete = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("audio_complete")},
            {QStringLiteral("socket_generation"), 1},
            {QStringLiteral("frame_count"), 4},
            {QStringLiteral("pcm_sha256"), QStringLiteral("abc")},
        });
        QVERIFY(complete.kind == Kivi::ServerMessage::Kind::AudioComplete);
        QCOMPARE(complete.frameCount, qint64(4));
        QCOMPARE(complete.pcmSha256, QStringLiteral("abc"));

        const Kivi::ServerMessage finalMessage = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatted_text"), QStringLiteral("Hello.")},
            {QStringLiteral("raw_transcript"), QStringLiteral("hello")},
            {QStringLiteral("resolved_persona"), QStringLiteral("work")},
            {QStringLiteral("resolved_preset"), QStringLiteral("casual")},
        });
        QVERIFY(finalMessage.kind == Kivi::ServerMessage::Kind::Final);
        QCOMPARE(finalMessage.formattedText, QStringLiteral("Hello."));
        QCOMPARE(finalMessage.rawTranscript, QStringLiteral("hello"));
        QCOMPARE(finalMessage.resolvedPersona, QStringLiteral("work"));
        QCOMPARE(finalMessage.resolvedPreset, QStringLiteral("casual"));

        const Kivi::ServerMessage interim = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("interim")},
            {QStringLiteral("text"), QStringLiteral("hel")},
            {QStringLiteral("segment_idx"), 0},
        });
        QVERIFY(interim.kind == Kivi::ServerMessage::Kind::Interim);
        QCOMPARE(interim.text, QStringLiteral("hel"));

        const Kivi::ServerMessage error = Kivi::parseServerMessage(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("code"), QStringLiteral("BAD")},
            {QStringLiteral("message"), QStringLiteral("no")},
        });
        QVERIFY(error.kind == Kivi::ServerMessage::Kind::Error);
        QCOMPARE(error.errorCode, QStringLiteral("BAD"));
    }

    void oauthSignInUrlsAndCallback() {
        const QString landing = QStringLiteral("https://kivi.sarvam.ai/auth/done/windows");
        QCOMPARE(KiviAuth::loginFlowUrl(landing),
                 QStringLiteral("https://login.sarvam.ai/identity/self-service/login/api?return_to=https%3A%2F%2Fkivi.sarvam.ai%2Fauth%2Fdone%2Fwindows&return_session_token_exchange_code=true"));
        const QString googleRedirect = QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth?client_id=abc&scope=openid+email&prompt=select_account");
        QCOMPARE(KiviAuth::googleStartUrl(googleRedirect),
                 QStringLiteral("https://kivi.sarvam.ai/auth/google/start?to=https%3A%2F%2Faccounts.google.com%2Fo%2Foauth2%2Fv2%2Fauth%3Fclient_id%3Dabc%26scope%3Dopenid%2Bemail%26prompt%3Dselect_account"));
        QCOMPARE(KiviAuth::tokenExchangeUrl(QStringLiteral("init/1"), QStringLiteral("code+2")),
                 QStringLiteral("https://login.sarvam.ai/identity/sessions/token-exchange?init_code=init%2F1&return_to_code=code%2B2"));

        QString code, error, flow;
        KiviAuth::parseOAuthCallback(QUrl(QStringLiteral("http://127.0.0.1:51234/callback?code=abc%2F123&flow=fl-1&state=ignored")),
                                     &code, &error, &flow);
        QCOMPARE(code, QStringLiteral("abc/123"));
        QCOMPARE(error, QString());
        QCOMPARE(flow, QStringLiteral("fl-1"));
        KiviAuth::parseOAuthCallback(QUrl(QStringLiteral("http://127.0.0.1:51234/callback?error=access_denied")),
                                     &code, &error, &flow);
        QCOMPARE(code, QString());
        QCOMPARE(error, QStringLiteral("access_denied"));
        QCOMPARE(flow, QString());
    }

    void refreshSendsCurrentTenant_data() {
        QTest::addColumn<QJsonObject>("claims");
        QTest::newRow("org and workspace") << QJsonObject{{"org_id", "org-chosen"},
                                                          {"workspace_id", "workspace-chosen"}};
        QTest::newRow("org only") << QJsonObject{{"org_id", "org-chosen"}};
        QTest::newRow("no claims") << QJsonObject();
    }

    void refreshSendsCurrentTenant() {
        QFETCH(QJsonObject, claims);
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QString session = dir.path() + "/session.json";
        QVERIFY(write(session, compactJson({{"sessionToken", "session-token"},
                                            {"orgJwt", fakeOrgJwt(claims)},
                                            {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                            {"userId", "user-1"}})));
        sarvam.respond = [](const FakeSarvam::Request &) {
            return FakeSarvam::Response{200, compactJson({{"token", "new"}, {"expires_at", "2099-01-01T00:00:00Z"}})};
        };
        AuthClient auth(nullptr, session);
        QVERIFY(auth.loadSaved());
        bool done = false;
        auth.currentBearer([&](bool, const QString &, const QString &) { done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 4000);
        QCOMPARE(sarvam.requests.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(sarvam.requests.first().body).object(), claims);
    }

    void signInSendsNoTenantAndRefreshKeepsIt() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QJsonObject tenant{{"org_id", "org-default"}, {"workspace_id", "workspace-default"}};
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt") {
                mints.append(QJsonDocument::fromJson(request.body).object());
                return FakeSarvam::Response{
                    200, compactJson({{"token", fakeOrgJwt(tenant)}, {"expires_at", "2099-01-01T00:00:00Z"}})};
            }
            if (request.path.startsWith("/identity/self-service/login/api"))
                return FakeSarvam::Response{
                    200, compactJson({{"id", "f1"},
                                      {"ui", QJsonObject{{"action", "https://login.sarvam.ai/identity/submit"}}}})};
            if (request.path == "/identity/submit")
                return FakeSarvam::Response{200, compactJson({{"session_token", "session-token"}})};
            return FakeSarvam::Response{200, compactJson({{"identity", QJsonObject{{"id", "user-1"}}}})};
        };
        AuthClient auth(nullptr, dir.path() + "/session.json");
        bool signedIn = false;
        auth.signInWithPassword("demo@example.com", "password", [&](bool ok, const QString &) { signedIn = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(signedIn, 4000);
        bool refreshed = false;
        auth.forceRefreshBearer([&](bool ok, const QString &, const QString &) { refreshed = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(refreshed, 4000);
        QCOMPARE(mints, (QList<QJsonObject>{QJsonObject(), tenant}));
    }

    void refreshRefusedByServer_data() {
        QTest::addColumn<QString>("code");
        QTest::addColumn<int>("refusals");
        QTest::addColumn<int>("withTenant");
        QTest::addColumn<int>("withoutTenant");
        QTest::addColumn<bool>("succeeds");
        QTest::newRow("removed from the org") << "NOT_AN_ORG_MEMBER" << 100 << 3 << 1 << true;
        QTest::newRow("removed from the workspace") << "WORKSPACE_ACCESS_DENIED" << 100 << 1 << 1 << true;
        QTest::newRow("membership not visible yet") << "NOT_AN_ORG_MEMBER" << 1 << 2 << 0 << true;
        QTest::newRow("network not allowed") << "IP_NOT_ALLOWED" << 100 << 1 << 0 << false;
    }

    void refreshRefusedByServer() {
        QFETCH(QString, code);
        QFETCH(int, refusals);
        QFETCH(int, withTenant);
        QFETCH(int, withoutTenant);
        QFETCH(bool, succeeds);
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QJsonObject tenant{{"org_id", "org-chosen"}, {"workspace_id", "workspace-chosen"}};
        const QString session = dir.path() + "/session.json";
        QVERIFY(write(session, compactJson({{"sessionToken", "session-token"},
                                            {"orgJwt", fakeOrgJwt(tenant)},
                                            {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                            {"userId", "user-1"}})));
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            mints.append(QJsonDocument::fromJson(request.body).object());
            if (!mints.last().isEmpty() && mints.size() <= refusals)
                return FakeSarvam::Response{403, compactJson({{"error", code}})};
            return FakeSarvam::Response{
                200, compactJson({{"token", fakeOrgJwt(mints.last())}, {"expires_at", "2099-01-01T00:00:00Z"}})};
        };
        AuthClient auth(nullptr, session);
        QVERIFY(auth.loadSaved());
        QSignalSpy tenantChanged(&auth, &AuthClient::tenantChanged);
        bool done = false;
        bool ok = false;
        auth.currentBearer([&](bool result, const QString &, const QString &) {
            done = true;
            ok = result;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QList<QJsonObject> expected(withTenant, tenant);
        expected.append(QList<QJsonObject>(withoutTenant));
        QCOMPARE(mints, expected);
        QCOMPARE(ok, succeeds);
        QVERIFY(auth.signedIn());
        QCOMPARE(auth.orgId(), withoutTenant ? QString() : QStringLiteral("org-chosen"));
        QCOMPARE(auth.workspaceId(), withoutTenant ? QString() : QStringLiteral("workspace-chosen"));
        QCOMPARE(tenantChanged.count(), withoutTenant);
    }

    void takesFollowTheWorkspaceAfterLosingOne() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QJsonObject fallback{{"org_id", org}, {"workspace_id", "33333333-3333-3333-3333-333333333333"}};
        const QJsonObject removed{{"org_id", org}, {"workspace_id", "22222222-2222-2222-2222-222222222222"}};
        DaemonHarness app;
        const QString data = app.dir.path() + "/data";
        QVERIFY(QDir().mkpath(data));
        QVERIFY(write(data + "/session.json", compactJson({{"sessionToken", "session-token"},
                                                           {"orgJwt", fakeOrgJwt(removed)},
                                                           {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                                           {"userId", "user-1"}})));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt") {
                if (!QJsonDocument::fromJson(request.body).object().isEmpty())
                    return FakeSarvam::Response{403, compactJson({{"error", "WORKSPACE_ACCESS_DENIED"}})};
                return FakeSarvam::Response{
                    200, compactJson({{"token", fakeOrgJwt(fallback)}, {"expires_at", "2099-01-01T00:00:00Z"}})};
            }
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("New words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        QCOMPARE(app.history().size(), 1);
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-7"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", fallback.value("workspace_id")},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(app.history().size(), 0);
    }

    void screenContextJsonAndRoles() {
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("entry")), QStringLiteral("AXTextField"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("text")), QStringLiteral("AXTextArea"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("label")), QStringLiteral("AXStaticText"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("filler")), QStringLiteral("AXGroup"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("push button")), QStringLiteral("AXButton"));
        QVERIFY(Kivi::screenContextJson(Kivi::ScreenContext()).isEmpty());

        Kivi::ScreenContext context;
        context.hasFocusedField = true;
        context.focusedField.appPid = 123;
        context.focusedField.appBundleId = QStringLiteral("telegramdesktop");
        context.focusedField.appLocalizedName = QStringLiteral("TelegramDesktop");
        context.focusedField.role = QStringLiteral("AXTextField");
        context.focusedField.title = QStringLiteral("Message");
        context.focusedField.value = QStringLiteral("hello world");
        context.focusedField.description = QStringLiteral("Type a message");
        context.focusedField.identifier = QStringLiteral("msg-input");
        context.hasCursorContext = true;
        context.cursorContext.textBefore = QStringLiteral("hello ");
        context.cursorContext.textAfter = QStringLiteral(" world");
        Kivi::ScreenNode node;
        node.bundleId = QStringLiteral("telegramdesktop");
        node.appName = QStringLiteral("TelegramDesktop");
        node.role = QStringLiteral("AXButton");
        node.title = QStringLiteral("Send");
        node.depth = 2;
        node.hasFrame = true;
        node.frame = Kivi::ScreenFrame{1, 2, 3, 4};
        node.hasIsFocused = true;
        node.isFocused = false;
        node.hasIsSelected = true;
        node.isSelected = false;
        context.screenNodes.append(node);

        const QJsonObject json = Kivi::screenContextJson(context);
        const QJsonObject field = json.value(QStringLiteral("focused_field")).toObject();
        QCOMPARE(field.value(QStringLiteral("app_pid")).toInt(), 123);
        QCOMPARE(field.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("telegramdesktop"));
        QCOMPARE(field.value(QStringLiteral("role")).toString(), QStringLiteral("AXTextField"));
        QCOMPARE(field.value(QStringLiteral("title")).toString(), QStringLiteral("Message"));
        QCOMPARE(field.value(QStringLiteral("value")).toString(), QStringLiteral("hello world"));
        QCOMPARE(field.value(QStringLiteral("description")).toString(), QStringLiteral("Type a message"));
        QCOMPARE(field.value(QStringLiteral("identifier")).toString(), QStringLiteral("msg-input"));
        const QJsonObject cursor = json.value(QStringLiteral("cursor_context")).toObject();
        QCOMPARE(cursor.value(QStringLiteral("text_before")).toString(), QStringLiteral("hello "));
        QCOMPARE(cursor.value(QStringLiteral("text_after")).toString(), QStringLiteral(" world"));
        const QJsonArray nodes = json.value(QStringLiteral("screen_nodes")).toArray();
        QCOMPARE(nodes.size(), 1);
        const QJsonObject nodeJson = nodes.first().toObject();
        QCOMPARE(nodeJson.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("telegramdesktop"));
        QCOMPARE(nodeJson.value(QStringLiteral("role")).toString(), QStringLiteral("AXButton"));
        QCOMPARE(nodeJson.value(QStringLiteral("title")).toString(), QStringLiteral("Send"));
        QCOMPARE(nodeJson.value(QStringLiteral("depth")).toInt(), 2);
        QCOMPARE(nodeJson.value(QStringLiteral("is_focused")).toBool(), false);
        QCOMPARE(nodeJson.value(QStringLiteral("is_selected")).toBool(), false);
        QCOMPARE(nodeJson.value(QStringLiteral("frame")).toObject().value(QStringLiteral("width")).toDouble(), 3.0);

        const QJsonObject eos = Kivi::buildEndOfSpeechJson(QStringLiteral("trace"), QString(), QString(),
                                                           QJsonObject(), false, context);
        QCOMPARE(eos.value(QStringLiteral("focused_field")).toObject().value(QStringLiteral("value")).toString(),
                 QStringLiteral("hello world"));
        QCOMPARE(eos.value(QStringLiteral("cursor_context")).toObject().value(QStringLiteral("text_before")).toString(),
                 QStringLiteral("hello "));
        QCOMPARE(eos.value(QStringLiteral("screen_nodes")).toArray().size(), 1);
    }

    void activeWindowParsingAndTerminals() {
        const ActiveWindow window = parseActiveWindow(QJsonObject{
            {QStringLiteral("class"), QStringLiteral("Alacritty")},
            {QStringLiteral("title"), QStringLiteral("zsh")},
            {QStringLiteral("address"), QStringLiteral("0xabc")},
            {QStringLiteral("pid"), 1234},
        });
        QVERIFY(window.valid);
        QCOMPARE(window.className, QStringLiteral("Alacritty"));
        QCOMPARE(window.title, QStringLiteral("zsh"));
        QCOMPARE(window.address, QStringLiteral("0xabc"));
        QCOMPARE(window.pid, qint64(1234));
        QVERIFY(!parseActiveWindow(QJsonObject()).valid);
        QVERIFY(isTerminalClass(QStringLiteral("Alacritty")));
        QVERIFY(isTerminalClass(QStringLiteral("org.wezfurlong.wezterm")));
        QVERIFY(isTerminalClass(QStringLiteral("org.gnome.Console")));
        QVERIFY(isTerminalClass(QStringLiteral("org.gnome.Ptyxis")));
        QVERIFY(isTerminalClass(QStringLiteral("xfce4-terminal")));
        QVERIFY(isTerminalClass(QStringLiteral("qterminal")));
        QVERIFY(isTerminalClass(QStringLiteral("kgx")));
        QVERIFY(!isTerminalClass(QStringLiteral("brave-origin")));
        QVERIFY(!isTerminalClass(QStringLiteral("steam")));
    }

    void voiceSendTriggerMatching() {
        QCOMPARE(Kivi::normalizeVoiceSendTrigger(QStringLiteral("  Send   now! ")),
                 QStringLiteral("Send now"));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QStringLiteral("send")));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QStringLiteral("send now")));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QStringLiteral("भेजो")));
        QVERIFY(!Kivi::isValidVoiceSendTrigger(QString()));
        QVERIFY(!Kivi::isValidVoiceSendTrigger(QStringLiteral("!!!")));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QString(64, QLatin1Char('a'))));
        QVERIFY(!Kivi::isValidVoiceSendTrigger(QString(65, QLatin1Char('a'))));

        auto check = [](const QString &input, const QString &trigger, bool matched, const QString &output) {
            const Kivi::VoiceSendMatch result = Kivi::stripVoiceSendTrigger(input, trigger);
            QVERIFY2(result.matched == matched,
                     qPrintable(input + QStringLiteral(" / ") + trigger));
            if (matched)
                QCOMPARE(result.text, output);
        };
        check(QStringLiteral("hello, hello, hello, send"), QStringLiteral("send"), true,
              QStringLiteral("hello, hello, hello"));
        check(QStringLiteral("Hello, hello, hello, send."), QStringLiteral("send"), true,
              QStringLiteral("Hello, hello, hello"));
        check(QStringLiteral("hello send"), QStringLiteral("send"), true, QStringLiteral("hello"));
        check(QStringLiteral("hello. send"), QStringLiteral("send"), true, QStringLiteral("hello."));
        check(QStringLiteral("hello; send"), QStringLiteral("send"), true, QStringLiteral("hello"));
        check(QStringLiteral("send"), QStringLiteral("send"), true, QString());
        check(QStringLiteral("SEND!"), QStringLiteral("send"), true, QString());
        check(QStringLiteral("send send"), QStringLiteral("send"), true, QStringLiteral("send"));
        check(QStringLiteral("resend"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("sender"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("please send this"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("hello send now"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("object.send"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("example.com/send"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("hello,send"), QStringLiteral("send"), false, QString());
        check(QStringLiteral("hello, send now."), QStringLiteral("send now"), true, QStringLiteral("hello"));
        check(QStringLiteral("hello, send   now"), QStringLiteral("send now"), true, QStringLiteral("hello"));
        check(QStringLiteral("नमस्ते, भेजो!"), QStringLiteral("भेजो"), true, QStringLiteral("नमस्ते"));
        check(QStringLiteral("hello CAFÉ"), QStringLiteral("café"), true, QStringLiteral("hello"));

        Kivi::VoiceSendSettings settings;
        settings.enabled = true;
        Kivi::VoiceSendTarget target;
        target.valid = true;
        target.hasAddress = true;
        target.hasPid = true;
        target.hasTitle = true;
        target.hasClass = true;
        Kivi::VoiceSendContext context;
        QVERIFY(Kivi::voiceSendEligible(settings, target, context));
        settings.autoPaste = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        settings.autoPaste = true;
        target.valid = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.valid = true;
        target.hasAddress = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.hasAddress = true;
        target.hasPid = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.hasPid = true;
        target.hasTitle = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.hasTitle = true;
        target.hasClass = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.hasClass = true;
        target.self = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.self = false;
        target.sensitive = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        target.sensitive = false;
        target.sensitiveUnverified = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        settings.allowUnverifiedFocus = true;
        QVERIFY(Kivi::voiceSendEligible(settings, target, context));
        settings.allowUnverifiedFocus = false;
        target.sensitiveUnverified = false;
        target.terminal = true;
        QVERIFY(Kivi::voiceSendEligible(settings, target, context));
        context.editMode = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        context.editMode = false;
        context.retry = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        context.retry = false;
        context.unsafe = true;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));
        context.unsafe = false;
        target.terminal = false;
        settings.enabled = false;
        QVERIFY(!Kivi::voiceSendEligible(settings, target, context));

        QVERIFY(Kivi::shouldStopForVoiceSend(QStringLiteral("hello send"), QStringLiteral("send"), true, true));
        QVERIFY(!Kivi::shouldStopForVoiceSend(QStringLiteral("hello send"), QStringLiteral("send"), true, false));
        QVERIFY(!Kivi::shouldStopForVoiceSend(QStringLiteral("hello send"), QStringLiteral("send"), false, true));
        QVERIFY(!Kivi::shouldStopForVoiceSend(QStringLiteral("hello"), QStringLiteral("send"), true, true));

        auto resolve = [](const QString &formatted, bool eligible, bool pressEnter, bool pending,
                          bool allowTerminals = true, bool targetTerminal = false) {
            return Kivi::resolveVoiceSendFinal(formatted, QStringLiteral("send"), eligible, pressEnter,
                                               allowTerminals, targetTerminal, pending);
        };
        Kivi::VoiceSendDecision decision =
            resolve(QStringLiteral("hello, send"), true, true, false);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, QStringLiteral("hello"));
        QVERIFY(decision.submit);
        QVERIFY(!decision.warning);
        QVERIFY(!decision.terminalWithheld);

        decision = resolve(QStringLiteral("hello"), true, true, false);
        QVERIFY(!decision.matched);
        QVERIFY(!decision.warning);
        QCOMPARE(decision.text, QStringLiteral("hello"));

        decision = resolve(QStringLiteral("hello"), true, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);

        decision = resolve(QStringLiteral("hello, send"), false, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);
        QCOMPARE(decision.text, QStringLiteral("hello, send"));

        decision = resolve(QString(), true, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);
        QVERIFY(decision.text.isEmpty());

        decision = resolve(QStringLiteral("send"), true, true, false);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(decision.submit);
        QVERIFY(!decision.warning);

        decision = resolve(QStringLiteral("send"), true, false, false);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(!decision.submit);
        QVERIFY(decision.emptyNoEnter);
        QVERIFY(decision.warning);

        decision = resolve(QStringLiteral("hello, send"), true, false, false);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, QStringLiteral("hello"));
        QVERIFY(!decision.submit);
        QVERIFY(!decision.emptyNoEnter);
        QVERIFY(!decision.warning);

        decision = resolve(QStringLiteral("hello, send"), true, true, false, false, true);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, QStringLiteral("hello"));
        QVERIFY(!decision.submit);
        QVERIFY(decision.terminalWithheld);
        QVERIFY(decision.warning);

        decision = resolve(QStringLiteral("hello, send"), true, true, false, true, true);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, QStringLiteral("hello"));
        QVERIFY(decision.submit);
        QVERIFY(!decision.terminalWithheld);
        QVERIFY(!decision.warning);

        decision = resolve(QStringLiteral("send"), true, true, false, false, true);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(!decision.submit);
        QVERIFY(decision.terminalWithheld);
        QVERIFY(decision.emptyNoEnter);
        QVERIFY(decision.warning);
    }

    void audioDevicePickerParsing() {
        const QByteArray sources = R"([
            {"name": "alsa_output.usb.monitor", "description": "Monitor of USB Audio",
             "monitor_source": "alsa_output.usb"},
            {"name": "alsa_input.usb.mic", "description": "USB Microphone", "monitor_source": ""},
            {"name": "alsa_input.builtin", "description": "", "monitor_source": ""},
            {"name": "alsa_input.usb.mic", "description": "Duplicate", "monitor_source": ""}
        ])";
        const QList<AudioInputDevice> devices = parsePactlSourcesJson(sources);
        QCOMPARE(devices.size(), 2);
        QCOMPARE(devices.at(0).name, QStringLiteral("alsa_input.usb.mic"));
        QCOMPARE(devices.at(0).description, QStringLiteral("USB Microphone"));
        QCOMPARE(devices.at(1).name, QStringLiteral("alsa_input.builtin"));
        QVERIFY(devices.at(1).description.isEmpty());
        QVERIFY(parsePactlSourcesJson("not json").isEmpty());
    }

    void settingsPersist() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/settings.json";
        const Settings defaults = Settings::load(path);
        QVERIFY(defaults.languageHint.isEmpty());
        QVERIFY(defaults.stylePreset.isEmpty());
        QCOMPARE(defaults.autoPaste, true);
        QCOMPARE(defaults.voiceSendEnabled, false);
        QCOMPARE(defaults.voiceSendTrigger, QStringLiteral("send"));
        QCOMPARE(defaults.voiceSendAutoStop, true);
        QCOMPARE(defaults.voiceSendPressEnter, true);
        QCOMPARE(defaults.voiceSendAllowTerminals, false);
        QCOMPARE(defaults.voiceSendAllowUnverifiedFocus, false);
        QCOMPARE(defaults.screenContext, false);
        QCOMPARE(defaults.clipboardHistory, false);
        QCOMPARE(defaults.appearance, QStringLiteral("system"));
        QCOMPARE(defaults.incognito, false);
        QCOMPARE(defaults.idleTimeoutSecs, 180);
        QCOMPARE(defaults.pillVisibility, QStringLiteral("show"));
        QCOMPARE(defaults.pillPosition, QStringLiteral("bottom"));
        QVERIFY(qFuzzyCompare(defaults.pillScale, 1.3));
        QCOMPARE(defaults.sounds, true);
        QCOMPARE(defaults.audioWhenDictating, QStringLiteral("keepPlaying"));
        QCOMPARE(Settings::audioWhenDictatingModes().size(), 5);
        for (const QString &mode : Settings::audioWhenDictatingModes()) {
            QCOMPARE(Settings::fromJson(QJsonObject{{QStringLiteral("audioWhenDictating"), mode}})
                         .audioWhenDictating,
                     mode);
        }

        Settings settings = defaults;
        settings.languageHint = QStringLiteral("hi-IN");
        settings.stylePreset = QStringLiteral("casual");
        settings.appearance = QStringLiteral("light");
        settings.incognito = true;
        settings.autoPaste = false;
        settings.voiceSendEnabled = true;
        settings.voiceSendTrigger = QStringLiteral("Send now");
        settings.voiceSendAutoStop = false;
        settings.voiceSendPressEnter = false;
        settings.voiceSendAllowTerminals = true;
        settings.voiceSendAllowUnverifiedFocus = true;
        settings.inputDevice = QStringLiteral("alsa_input.test");
        settings.screenContext = true;
        settings.clipboardHistory = true;
        settings.idleTimeoutSecs = 600;
        settings.pillVisibility = QStringLiteral("auto");
        settings.pillPosition = QStringLiteral("top");
        settings.pillScale = 1.5;
        settings.sounds = false;
        settings.audioWhenDictating = QStringLiteral("muffle");
        QVERIFY(settings.save(path));

        const Settings loaded = Settings::load(path);
        QCOMPARE(loaded.languageHint, QStringLiteral("hi-IN"));
        QCOMPARE(loaded.stylePreset, QStringLiteral("casual"));
        QCOMPARE(loaded.appearance, QStringLiteral("light"));
        QCOMPARE(loaded.incognito, true);
        QCOMPARE(loaded.autoPaste, false);
        QCOMPARE(loaded.voiceSendEnabled, true);
        QCOMPARE(loaded.voiceSendTrigger, QStringLiteral("Send now"));
        QCOMPARE(loaded.voiceSendAutoStop, false);
        QCOMPARE(loaded.voiceSendPressEnter, false);
        QCOMPARE(loaded.voiceSendAllowTerminals, true);
        QCOMPARE(loaded.voiceSendAllowUnverifiedFocus, true);
        QCOMPARE(loaded.inputDevice, QStringLiteral("alsa_input.test"));
        QCOMPARE(loaded.screenContext, true);
        QCOMPARE(loaded.clipboardHistory, true);
        QCOMPARE(loaded.idleTimeoutSecs, 600);
        QCOMPARE(loaded.pillVisibility, QStringLiteral("auto"));
        QCOMPARE(loaded.pillPosition, QStringLiteral("top"));
        QVERIFY(qFuzzyCompare(loaded.pillScale, 1.5));
        QCOMPARE(loaded.sounds, false);
        QCOMPARE(loaded.audioWhenDictating, QStringLiteral("muffle"));

        const Settings invalid = Settings::fromJson(QJsonObject{
            {QStringLiteral("languageHint"), QStringLiteral("xx")},
            {QStringLiteral("stylePreset"), QStringLiteral("bogus")},
            {QStringLiteral("appearance"), QStringLiteral("bogus")},
            {QStringLiteral("idleTimeoutSecs"), 5},
            {QStringLiteral("pillVisibility"), QStringLiteral("bogus")},
            {QStringLiteral("pillPosition"), QStringLiteral("bogus")},
            {QStringLiteral("pillScale"), 9.0},
            {QStringLiteral("autoPaste"), false},
            {QStringLiteral("voiceSendEnabled"), true},
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("!!!")},
            {QStringLiteral("audioWhenDictating"), QStringLiteral("bogus")},
        });
        QVERIFY(invalid.languageHint.isEmpty());
        QVERIFY(invalid.stylePreset.isEmpty());
        QCOMPARE(invalid.appearance, QStringLiteral("system"));
        QCOMPARE(invalid.idleTimeoutSecs, 30);
        QCOMPARE(invalid.autoPaste, false);
        QCOMPARE(invalid.voiceSendEnabled, false);
        QCOMPARE(invalid.voiceSendTrigger, QStringLiteral("send"));
        QCOMPARE(invalid.voiceSendAutoStop, true);
        QCOMPARE(invalid.voiceSendPressEnter, true);
        QCOMPARE(invalid.voiceSendAllowTerminals, false);
        QCOMPARE(invalid.voiceSendAllowUnverifiedFocus, false);
        QCOMPARE(invalid.screenContext, false);
        QCOMPARE(invalid.clipboardHistory, false);
        QCOMPARE(invalid.pillVisibility, QStringLiteral("show"));
        QCOMPARE(invalid.pillPosition, QStringLiteral("bottom"));
        QVERIFY(qFuzzyCompare(invalid.pillScale, 1.6));
        QCOMPARE(invalid.sounds, true);
        QCOMPARE(invalid.audioWhenDictating, QStringLiteral("keepPlaying"));

        const Settings normalized = Settings::fromJson(QJsonObject{
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("  Send   now! ")},
        });
        QCOMPARE(normalized.voiceSendTrigger, QStringLiteral("Send now"));
        QCOMPARE(normalized.voiceSendEnabled, false);
    }

    void usageModel() {
        QCOMPARE(Kivi::formatIndianNumber(100000), QStringLiteral("1,00,000"));
        const QJsonObject weekly{{QStringLiteral("allowed"), true},
                                 {QStringLiteral("disabled"), false},
                                 {QStringLiteral("plan"), QStringLiteral("pro")},
                                 {QStringLiteral("weekly_word_limit"), 100000},
                                 {QStringLiteral("weekly_billable_word_count"), 4791},
                                 {QStringLiteral("weekly_words_remaining"), 95209},
                                 {QStringLiteral("monthly_word_limit"), QJsonValue()},
                                 {QStringLiteral("billable_word_count"), 12191},
                                 {QStringLiteral("words_remaining"), QJsonValue()},
                                 {QStringLiteral("period_end"), QStringLiteral("2027-01-01")}};
        Kivi::PlanUsage usage = Kivi::parseUsage(weekly);
        QVERIFY(usage.valid);
        QVERIFY(usage.weekly);
        QVERIFY(usage.hasLimit);
        QCOMPARE(usage.words, 4791);
        QCOMPARE(usage.limit, 100000);
        QCOMPARE(usage.planDisplay(), QStringLiteral("Pro"));
        QCOMPARE(usage.usageText(), QStringLiteral("4,791 / 1,00,000 words this week"));
        QCOMPARE(usage.tooltip(), QStringLiteral("4,791 of 1,00,000 words this week"));
        QCOMPARE(usage.remainingText(), QStringLiteral("95,209 left"));
        QCOMPARE(usage.resetLine(), QStringLiteral("Resets on Monday"));
        QCOMPARE(usage.wordsBenefit(), QStringLiteral("1,00,000 / week"));
        QVERIFY(!usage.limitReached());
        QVERIFY(usage.isCapped());
        QVERIFY(qAbs(usage.fraction() - 0.04791) < 0.0001);
        QVERIFY(usage.limitText().isEmpty());

        const QJsonObject entitlement{{QStringLiteral("plan"), QStringLiteral("pro")},
                                      {QStringLiteral("grant_applies_to_session"), true},
                                      {QStringLiteral("plan_expires_at"), QStringLiteral("2027-01-10T18:30:00Z")}};
        usage = Kivi::applyEntitlement(usage, entitlement);
        QVERIFY(usage.entitlementLoaded);
        QVERIFY(!usage.hasGrant);
        QVERIFY(usage.licenceText().isEmpty());

        const QJsonObject grantEntitlement{
            {QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), false},
            {QStringLiteral("grant"), QJsonObject{{QStringLiteral("expires_at"), QStringLiteral("2027-01-10T10:00:00Z")},
                                                   {QStringLiteral("org_name"), QStringLiteral("Acme")}}}};
        Kivi::PlanUsage granted = Kivi::applyEntitlement(Kivi::parseUsage(weekly), grantEntitlement);
        QVERIFY(granted.hasGrant);
        QCOMPARE(granted.licenceText(), QStringLiteral("Active until 10 Jan 2027"));
        QCOMPARE(granted.licenceNote(), QStringLiteral("This license is on Acme. Switch to it to use Pro."));

        const QJsonObject personalGrant{
            {QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), false},
            {QStringLiteral("grant"), QJsonObject{{QStringLiteral("expires_at"), QStringLiteral("2027-01-10T10:00:00Z")}}}};
        const Kivi::PlanUsage personal = Kivi::applyEntitlement(Kivi::parseUsage(weekly), personalGrant);
        QVERIFY(personal.hasGrant);
        QCOMPARE(personal.licenceNote(), QStringLiteral("This license is on your personal account. Switch to it to use Pro."));

        const QJsonObject disabled{{QStringLiteral("disabled"), true}};
        QCOMPARE(Kivi::parseUsage(disabled).resetLine(),
                 QStringLiteral("This account is turned off. Contact Sarvam support to turn it back on."));
        const QJsonObject orgDisabled{{QStringLiteral("allowed"), false},
                                      {QStringLiteral("reason"), QStringLiteral("org_disabled")}};
        QCOMPARE(Kivi::parseUsage(orgDisabled).resetLine(),
                 QStringLiteral("This account is turned off. Contact Sarvam support to turn it back on."));

        const QJsonObject blocked{{QStringLiteral("allowed"), false},
                                  {QStringLiteral("reason"), QStringLiteral("weekly_word_limit_exceeded")},
                                  {QStringLiteral("weekly_word_limit"), 1000},
                                  {QStringLiteral("weekly_billable_word_count"), 1000},
                                  {QStringLiteral("weekly_words_remaining"), 0}};
        const Kivi::PlanUsage exhausted = Kivi::parseUsage(blocked);
        QVERIFY(exhausted.limitReached());
        QVERIFY(exhausted.isHigh());
        QCOMPARE(exhausted.fraction(), 1.0);
        QCOMPARE(exhausted.limitText(), QStringLiteral("You've used this week's words. They reset on Monday."));
        QCOMPARE(exhausted.resetLine(), QStringLiteral("You've used this week's words. They reset on Monday."));

        const QJsonObject monthly{{QStringLiteral("allowed"), true},
                                  {QStringLiteral("plan"), QStringLiteral("free")},
                                  {QStringLiteral("billable_word_count"), 4500},
                                  {QStringLiteral("monthly_word_limit"), 5000},
                                  {QStringLiteral("words_remaining"), 500},
                                  {QStringLiteral("period_end"), QStringLiteral("2027-01-01")}};
        const Kivi::PlanUsage monthlyUsage = Kivi::parseUsage(monthly);
        QVERIFY(!monthlyUsage.weekly);
        QCOMPARE(monthlyUsage.usageText(), QStringLiteral("4,500 / 5,000 words this month"));
        QCOMPARE(monthlyUsage.resetLine(), QStringLiteral("Resets on 1 January"));
        QCOMPARE(monthlyUsage.remainingText(), QStringLiteral("500 left"));
        QCOMPARE(monthlyUsage.wordsBenefit(), QStringLiteral("5,000 / month"));
        QVERIFY(monthlyUsage.isHigh());

        const QJsonObject unlimited{{QStringLiteral("allowed"), true},
                                    {QStringLiteral("billable_word_count"), 12},
                                    {QStringLiteral("monthly_word_limit"), QJsonValue()}};
        const Kivi::PlanUsage unlimitedUsage = Kivi::parseUsage(unlimited);
        QVERIFY(!unlimitedUsage.hasLimit);
        QVERIFY(!unlimitedUsage.isCapped());
        QCOMPARE(unlimitedUsage.wordsBenefit(), QStringLiteral("Unlimited"));
        QCOMPARE(unlimitedUsage.usageText(), QStringLiteral("12 words this month"));
    }

    void muffleDspBehavior() {
        constexpr int kRate = 48000;
        constexpr int kFrames = kRate;
        QVector<float> input(kFrames);
        for (int i = 0; i < kFrames; ++i)
            input[i] = 0.25f * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / kRate);

        Kivi::MuffleDsp::Processor bypass(kRate);
        QVector<float> outL(kFrames);
        QVector<float> outR(kFrames);
        bypass.process(input.constData(), input.constData(), outL.data(), outR.data(), kFrames);
        QVERIFY(outL == input);
        QVERIFY(bypass.isBypassed());

        const auto measure = [&](double frequency, bool active) -> double {
            QVector<float> sine(kFrames);
            QVector<float> left(kFrames);
            QVector<float> right(kFrames);
            for (int i = 0; i < kFrames; ++i)
                sine[i] = 0.25f * std::sin(2.0 * 3.14159265358979323846 * frequency * i / kRate);
            Kivi::MuffleDsp::Processor processor(kRate);
            if (active)
                processor.trigger();
            for (int offset = 0; offset < kFrames; offset += 128)
                processor.process(sine.constData() + offset, sine.constData() + offset,
                                  left.data() + offset, right.data() + offset, 128);
            double sum = 0.0;
            double peak = 0.0;
            const int start = kFrames - kRate / 4;
            for (int i = start; i < kFrames; ++i) {
                if (!std::isfinite(left.at(i)) || peak > 1.0 || std::abs(left.at(i)) > 1.0)
                    return -999.0;
                peak = std::max(peak, std::abs(static_cast<double>(left.at(i))));
                sum += static_cast<double>(left.at(i)) * left.at(i);
            }
            const double inputRms = 0.25 / std::sqrt(2.0);
            const double outputRms = std::sqrt(sum / (kFrames - start));
            return 20.0 * std::log10(std::max(outputRms, 1e-9) / inputRms);
        };

        const double bassGain = measure(90.0, true);
        const double midGain = measure(1000.0, true);
        const double trebleGain = measure(8000.0, true);
        QVERIFY2(bassGain > -11.0 && bassGain < -4.0, qPrintable(QString::number(bassGain)));
        QVERIFY2(midGain < -40.0, qPrintable(QString::number(midGain)));
        QVERIFY2(trebleGain < -80.0, qPrintable(QString::number(trebleGain)));
        QVERIFY2(bassGain - midGain > 30.0, qPrintable(QString::number(bassGain - midGain)));

        Kivi::MuffleDsp::Processor ramp(kRate);
        ramp.trigger();
        QVector<float> rampIn(kRate, 0.2f);
        QVector<float> rampL(128);
        QVector<float> rampR(128);
        ramp.process(rampIn.constData(), rampIn.constData(), rampL.data(), rampR.data(), 128);
        QVERIFY2(std::abs(rampL.at(0) - 0.2f) < 0.002f,
                 qPrintable(QString::number(rampL.at(0))));
        ramp.release();
        QVector<float> releaseIn(kRate, 0.1f);
        QVector<float> releaseL(kRate);
        QVector<float> releaseR(kRate);
        ramp.process(releaseIn.constData(), releaseIn.constData(), releaseL.data(), releaseR.data(),
                     kRate / 10);
        QVERIFY(!ramp.isBypassed());
        ramp.process(releaseIn.constData() + kRate / 10, releaseIn.constData() + kRate / 10,
                     releaseL.data() + kRate / 10, releaseR.data() + kRate / 10,
                     kRate - kRate / 10);
        QVERIFY(ramp.isBypassed());
        QVERIFY2(std::abs(releaseL.at(kRate - 1) - 0.1f) < 0.001f,
                 qPrintable(QString::number(releaseL.at(kRate - 1))));
    }

    void muffleSinkParser() {
        const QByteArray sinks =
            "61 alsa_output.earpods PipeWire s24le 2ch 48000Hz RUNNING\n"
            "176 superwhisper_muffle PipeWire float32le 2ch 48000Hz SUSPENDED\n";
        const QHash<int, QString> names = Kivi::parseSinkNames(sinks);
        QCOMPARE(names.value(61), QStringLiteral("alsa_output.earpods"));
        QCOMPARE(names.value(176), QStringLiteral("superwhisper_muffle"));

        const QByteArray inputs =
            "Sink Input #7467\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tVolume: front-left: 65536 / 100% / 0.00 dB,   front-right: 32768 / 50% / -6.02 dB\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Brave\"\n"
            "\t\tmedia.name = \"Playback\"\n"
            "\t\tnode.name = \"Brave\"\n"
            "\n"
            "Sink Input #7247\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tmedia.role = \"event\"\n"
            "\t\tmedia.name = \"kivi\"\n"
            "\t\tnode.name = \"kivi\"\n"
            "\n"
            "Sink Input #177\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tnode.name = \"superwhisper_muffle_output\"\n"
            "\t\tnode.link-group = \"superwhisper-muffle\"\n"
            "\n"
            "Sink Input #900\n"
            "\tSink: 61\n"
            "\tCorked: yes\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Spotify\"\n";
        const QVector<Kivi::SinkInputInfo> parsed = Kivi::parseSinkInputs(inputs);
        QCOMPARE(parsed.size(), 4);
        QCOMPARE(parsed.at(0).id, 7467);
        QCOMPARE(parsed.at(0).sinkId, 61);
        QCOMPARE(parsed.at(0).channelVolumes.size(), 2);
        QCOMPARE(parsed.at(0).channelVolumes.at(0), 65536);
        QCOMPARE(parsed.at(0).channelVolumes.at(1), 32768);
        QVERIFY(Kivi::isEligibleBackgroundStream(parsed.at(0), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(1), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(2), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(3), 1234));
        for (const char *mode : {"keepPlaying", "lower", "mute", "pause", "muffle"}) {
            QCOMPARE(Kivi::playbackModeKey(Kivi::playbackModeFromString(QString::fromLatin1(mode))),
                     QString::fromLatin1(mode));
        }
        QCOMPARE(Kivi::playbackModeKey(Kivi::playbackModeFromString(QStringLiteral("bogus"))),
                 QStringLiteral("keepPlaying"));
    }

    void mufflePluginDescriptor() {
        const QString path = QCoreApplication::applicationDirPath()
                             + QStringLiteral("/libkivi_muffle.so");
        QVERIFY2(QFileInfo::exists(path), qPrintable(path));
        QLibrary library(path);
        QVERIFY2(library.load(), qPrintable(library.errorString()));
        using DescriptorFn = const void *(*)(unsigned long);
        auto descriptor = reinterpret_cast<DescriptorFn>(library.resolve("ladspa_descriptor"));
        QVERIFY(descriptor);
        QVERIFY(descriptor(0));
        QVERIFY(!descriptor(1));
    }

    void playbackControllerModes() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fakeBin = dir.path() + QStringLiteral("/bin");
        QVERIFY(QDir().mkpath(fakeBin));
        const QString logPath = dir.path() + QStringLiteral("/pactl.log");
        const QString fakePactl = fakeBin + QStringLiteral("/pactl");
        QVERIFY(write(fakePactl, QByteArrayLiteral(
            "#!/bin/sh\n"
            "echo \"$*\" >> \"$KIVI_FAKE_PACTL_LOG\"\n"
            "case \"$*\" in\n"
            "  'list sink-inputs')\n"
            "    cat <<'EOF'\n"
            "Sink Input #7467\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tVolume: front-left: 32768 / 50% / -6.02 dB,   front-right: 32768 / 50% / -6.02 dB\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Brave\"\n"
            "\t\tmedia.name = \"Playback\"\n"
            "\t\tnode.name = \"Brave\"\n"
            "EOF\n"
            "    ;;\n"
            "  'list sinks short')\n"
            "    printf '61\\talsa_output.earpods\\tPipeWire\\ts16le\\tRUNNING\\n176\\tkivi_muffle\\tPipeWire\\tfloat32le\\tRUNNING\\n'\n"
            "    ;;\n"
            "  'get-default-sink') echo alsa_output.earpods ;;\n"
            "esac\n"
            "exit 0\n")));
        QVERIFY(QFile::setPermissions(fakePactl, QFile::ReadOwner | QFile::WriteOwner
                                                   | QFile::ExeOwner));

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldRuntime = qgetenv("KIVI_RUNTIME_DIR");
        const QByteArray oldLog = qgetenv("KIVI_FAKE_PACTL_LOG");
        struct Guard {
            QByteArray path;
            QByteArray runtime;
            QByteArray log;
            ~Guard() {
                qputenv("PATH", path);
                qputenv("KIVI_RUNTIME_DIR", runtime);
                qputenv("KIVI_FAKE_PACTL_LOG", log);
            }
        } guard{oldPath, oldRuntime, oldLog};
        qputenv("PATH", fakeBin.toUtf8() + ':' + oldPath);
        qputenv("KIVI_RUNTIME_DIR", dir.path().toUtf8() + "/run");
        qputenv("KIVI_FAKE_PACTL_LOG", logPath.toUtf8());

        const auto log = [&] {
            QFile file(logPath);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const auto clearLog = [&] {
            QFile file(logPath);
            if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                file.write(QByteArray());
        };
        const auto waitForLog = [&](const QByteArray &needle) {
            QTRY_VERIFY_WITH_TIMEOUT(log().contains(needle), 2500);
        };

        Kivi::PlaybackController controller;
        controller.setMode(Kivi::PlaybackMode::Muffle);
        waitForLog("move-sink-input 7467 kivi_muffle");
        QVERIFY(controller.mode() == Kivi::PlaybackMode::Muffle);
        clearLog();
        controller.setMode(Kivi::PlaybackMode::KeepPlaying);
        waitForLog("move-sink-input 7467 alsa_output.earpods");

        clearLog();
        controller.setMode(Kivi::PlaybackMode::Lower);
        controller.setDictating(true);
        waitForLog("set-sink-input-volume 7467 9830 9830");
        clearLog();
        controller.setDictating(false);
        waitForLog("set-sink-input-volume 7467 32768 32768");

        clearLog();
        controller.setMode(Kivi::PlaybackMode::Mute);
        controller.setDictating(true);
        waitForLog("set-sink-input-mute 7467 1");
        clearLog();
        controller.setDictating(false);
        waitForLog("set-sink-input-mute 7467 0");
    }

    void clipboardHistoryBehavior() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/clipboard-history.json";

        Kivi::ClipboardHistory history(path);
        history.setEnabled(true);
        history.setOwner(QStringLiteral("owner-a"));
        QCOMPARE(history.count(), 0);
        QCOMPARE(history.owner(), QStringLiteral("owner-a"));

        history.recordText(QStringLiteral("hello"), QStringLiteral("general"));
        QCOMPARE(history.count(), 1);
        history.recordText(QStringLiteral("hello"), QStringLiteral("general"));
        QCOMPARE(history.count(), 1);
        QVariantList rows = history.rows();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value(QStringLiteral("source")).toString(), QStringLiteral("general"));

        history.recordText(QStringLiteral("hello"), QStringLiteral("kivi"));
        QCOMPARE(history.count(), 2);
        rows = history.rows();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value(QStringLiteral("source")).toString(), QStringLiteral("clubbed"));
        QCOMPARE(history.rows(QStringLiteral("kivi")).size(), 1);
        QCOMPARE(history.rows(QStringLiteral("general")).size(), 1);

        history.recordText(QStringLiteral("world"), QStringLiteral("general"));
        QCOMPARE(history.count(), 3);
        QCOMPARE(history.rows().size(), 2);
        QCOMPARE(history.rows(QStringLiteral("general")).size(), 2);
        QCOMPARE(history.rows(QStringLiteral("all"), QStringLiteral("wor")).size(), 1);

        Kivi::ClipboardHistory other(path);
        other.setEnabled(true);
        other.setOwner(QStringLiteral("owner-b"));
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        other.setOwner(QStringLiteral("owner-a"));
        QCOMPARE(other.count(), 3);
        QCOMPARE(other.rows().size(), 2);

        other.setEnabled(false);
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        other.recordText(QStringLiteral("ignored"), QStringLiteral("general"));
        QCOMPARE(other.count(), 0);
        other.setEnabled(true);
        QCOMPARE(other.count(), 3);

        other.setIncognito(true);
        other.recordText(QStringLiteral("secret"), QStringLiteral("general"));
        QCOMPARE(other.count(), 3);
        QVERIFY(other.rows(QStringLiteral("all"), QStringLiteral("secret")).isEmpty());
        QCOMPARE(other.rows().size(), 2);
        other.setIncognito(false);

        other.recordText(QString(20001, QLatin1Char('x')), QStringLiteral("general"));
        QCOMPARE(other.count(), 3);

        other.removeText(QStringLiteral("world"));
        QCOMPARE(other.count(), 2);
        QCOMPARE(other.rows().size(), 1);
        other.clear();
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY(other.persistenceError().isEmpty());
    }

    void audioLevelCuesAndPillGeometry() {
        QCOMPARE(audioLevelFromPcm16(QByteArray(), 0.4), 0.4);
        const QByteArray silence(1600, '\0');
        QCOMPARE(audioLevelFromPcm16(silence, 0.0), 0.0);

        QByteArray loud;
        loud.resize(1600);
        for (int i = 0; i < 800; ++i) {
            loud[i * 2] = static_cast<char>(0xFF);
            loud[i * 2 + 1] = static_cast<char>(0x7F);
        }
        const double first = audioLevelFromPcm16(loud, 0.0);
        QVERIFY(qAbs(first - 0.3) < 0.001);
        const double second = audioLevelFromPcm16(loud, first);
        QVERIFY(qAbs(second - 0.51) < 0.001);

        QCOMPARE(CuePlayer::assetUrl(CuePlayer::Cue::Start), QUrl(QStringLiteral("qrc:/sounds/start.wav")));
        QCOMPARE(CuePlayer::assetUrl(CuePlayer::Cue::Stop), QUrl(QStringLiteral("qrc:/sounds/stop.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/start.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/stop.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/complete.wav")));
        QCOMPARE(CuePlayer::volume(CuePlayer::Cue::Start), 1.0);
        QCOMPARE(CuePlayer::volume(CuePlayer::Cue::Error), 0.2);
        CuePlayer player;
        player.setEnabled(false);
        QVERIFY(!player.enabled());
        player.play(CuePlayer::Cue::Start);
        player.setEnabled(true);
        QVERIFY(player.enabled());

        QCOMPARE(KiviPill::windowSize(1.3), QSize(90, 39));
        QCOMPARE(KiviPill::layerMargins(1.3, true, 1920), QMargins(915, 21, 0, 0));
        QCOMPARE(KiviPill::layerMargins(1.3, false, 1920), QMargins(915, 0, 0, 5));
    }

    void editRequestHelpers() {
        const QJsonObject body = Kivi::buildTextEditRequest(
            QStringLiteral("Hello world"), QStringLiteral("make it formal"),
            QStringLiteral("org.gnome.TextEditor"), QStringLiteral("Text Editor"));
        QCOMPARE(body.value(QStringLiteral("text")).toString(), QStringLiteral("Hello world"));
        QCOMPARE(body.value(QStringLiteral("mode")).toString(), QStringLiteral("text_edit"));
        QCOMPARE(body.value(QStringLiteral("persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(body.value(QStringLiteral("edit_request_text")).toString(), QStringLiteral("make it formal"));
        QCOMPARE(body.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("org.gnome.TextEditor"));
        QCOMPARE(body.value(QStringLiteral("app_name")).toString(), QStringLiteral("Text Editor"));
        QVERIFY(!body.contains(QStringLiteral("formatting_enabled")));
        QCOMPARE(Kivi::editResultText(QJsonObject{{QStringLiteral("text"), QStringLiteral("Hello, world!")}}),
                 QStringLiteral("Hello, world!"));
        QVERIFY(Kivi::editResultText(QJsonObject()).isEmpty());
        Kivi::ScreenTarget empty;
        bool sensitive = true;
        QVERIFY(Kivi::captureSelectedText(empty, 100, &sensitive).isEmpty());
        QVERIFY(!sensitive);
    }

    void memoryForestHelpers() {
        const QJsonObject forest{
            {QStringLiteral("scope_catalog"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("everywhere")},
                            {QStringLiteral("scope_type"), QStringLiteral("everywhere")}},
                QJsonObject{{QStringLiteral("id"), QStringLiteral("persona")},
                            {QStringLiteral("scope_type"), QStringLiteral("persona")},
                            {QStringLiteral("ancestor_scope_node_ids"), QJsonArray{QStringLiteral("everywhere")}}},
            }},
            {QStringLiteral("dictionary_metadata"), QJsonObject{
                {QStringLiteral("version"), 1},
                {QStringLiteral("terms"), QJsonArray{
                    QJsonObject{{QStringLiteral("object_id"), QStringLiteral("term-1")},
                                {QStringLiteral("categories"), QJsonArray{QStringLiteral("people")}},
                                {QStringLiteral("usage_count"), 3}},
                }},
            }},
            {QStringLiteral("trees"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("node"), QJsonObject{
                        {QStringLiteral("id"), QStringLiteral("term-1")},
                        {QStringLiteral("canonical_words"), QStringLiteral("Pratham")},
                        {QStringLiteral("description"), QStringLiteral("Pratham")},
                        {QStringLiteral("state"), QStringLiteral("active")},
                        {QStringLiteral("kind"), QStringLiteral("entity")},
                        {QStringLiteral("origin"), QStringLiteral("manual")},
                        {QStringLiteral("learning_enabled"), true},
                        {QStringLiteral("created_at"), QStringLiteral("2026-01-01T00:00:00Z")},
                        {QStringLiteral("scopes"), QJsonArray{
                            QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("everywhere")},
                                        {QStringLiteral("display_name"), QStringLiteral("Everywhere")}},
                        }},
                    }},
                    {QStringLiteral("aliases"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), QStringLiteral("alias-generated")},
                                    {QStringLiteral("heard_form"), QStringLiteral("pratham")},
                                    {QStringLiteral("alias_source"), QStringLiteral("generated")}},
                        QJsonObject{{QStringLiteral("id"), QStringLiteral("alias-manual")},
                                    {QStringLiteral("heard_form"), QStringLiteral("pratam")},
                                    {QStringLiteral("alias_source"), QStringLiteral("manual")}},
                    }},
                    {QStringLiteral("children"), QJsonArray()},
                },
                QJsonObject{
                    {QStringLiteral("node"), QJsonObject{
                        {QStringLiteral("id"), QStringLiteral("dormant-1")},
                        {QStringLiteral("canonical_words"), QStringLiteral("Dormant")},
                        {QStringLiteral("description"), QStringLiteral("Dormant")},
                        {QStringLiteral("state"), QStringLiteral("dormant")},
                        {QStringLiteral("kind"), QStringLiteral("entity")},
                        {QStringLiteral("scopes"), QJsonArray()},
                    }},
                    {QStringLiteral("aliases"), QJsonArray()},
                    {QStringLiteral("children"), QJsonArray()},
                },
            }},
            {QStringLiteral("tombstones"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("tombstone-1")},
                            {QStringLiteral("canonical_words"), QStringLiteral("Old")},
                            {QStringLiteral("description"), QStringLiteral("Old")},
                            {QStringLiteral("reason"), QStringLiteral("deleted")},
                            {QStringLiteral("scopes"), QJsonArray{
                                QJsonObject{{QStringLiteral("display_name"), QStringLiteral("Everywhere")}},
                            }}},
            }},
        };

        QCOMPARE(Kivi::everywhereScopeId(forest), QStringLiteral("everywhere"));
        const QJsonObject create = Kivi::buildCreateMemoryRequest(
            QStringLiteral("creation-id"), QStringLiteral("Kavi"), QStringLiteral("A name"),
            QStringLiteral("people"), QStringLiteral("everywhere"));
        QCOMPARE(create.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Kavi"));
        QCOMPARE(create.value(QStringLiteral("description")).toString(), QStringLiteral("A name"));
        QCOMPARE(create.value(QStringLiteral("scope_refs")).toArray().at(0).toString(), QStringLiteral("everywhere"));
        QCOMPARE(create.value(QStringLiteral("categories")).toArray().at(0).toString(), QStringLiteral("people"));
        QCOMPARE(create.value(QStringLiteral("learning_enabled")).toBool(), true);
        const QJsonObject createOther = Kivi::buildCreateMemoryRequest(
            QStringLiteral("creation-id"), QStringLiteral("Kavi"), QString(), QStringLiteral("other"),
            QStringLiteral("everywhere"));
        QCOMPARE(createOther.value(QStringLiteral("description")).toString(), QStringLiteral("Kavi"));
        QVERIFY(createOther.value(QStringLiteral("categories")).toArray().isEmpty());
        const QJsonObject edit = Kivi::buildEditMemoryRequest(QStringLiteral("Kavi"), QString(), QStringLiteral("places"));
        QCOMPARE(edit.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Kavi"));
        QCOMPARE(edit.value(QStringLiteral("categories")).toArray().at(0).toString(), QStringLiteral("places"));
        QJsonObject multiCategoryForest = forest;
        QJsonObject metadata = multiCategoryForest.value(QStringLiteral("dictionary_metadata")).toObject();
        QJsonArray metadataTerms = metadata.value(QStringLiteral("terms")).toArray();
        QJsonObject termMetadata = metadataTerms.at(0).toObject();
        termMetadata.insert(QStringLiteral("categories"),
                            QJsonArray{QStringLiteral("people"), QStringLiteral("entities")});
        metadataTerms[0] = termMetadata;
        metadata.insert(QStringLiteral("terms"), metadataTerms);
        multiCategoryForest.insert(QStringLiteral("dictionary_metadata"), metadata);
        const QJsonArray kept = Kivi::resolvedMemoryEditCategories(
            multiCategoryForest, QStringLiteral("term-1"), QStringLiteral("people"));
        QCOMPARE(kept.size(), 2);
        QCOMPARE(kept.at(0).toString(), QStringLiteral("people"));
        QCOMPARE(kept.at(1).toString(), QStringLiteral("entities"));
        const QJsonObject keptEdit = Kivi::buildEditMemoryRequest(
            QStringLiteral("Kavi"), QString(), QStringLiteral("people"), kept);
        QCOMPARE(keptEdit.value(QStringLiteral("categories")).toArray().size(), 2);
        QCOMPARE(keptEdit.value(QStringLiteral("categories")).toArray().at(1).toString(),
                 QStringLiteral("entities"));
        const QJsonArray cleared = Kivi::resolvedMemoryEditCategories(
            forest, QStringLiteral("term-1"), QStringLiteral("other"));
        QVERIFY(cleared.isEmpty());
        const QJsonObject alias = Kivi::buildCreateAliasRequest(QStringLiteral("alias-id"), QStringLiteral("cavi"));
        QCOMPARE(alias.value(QStringLiteral("heard_form")).toString(), QStringLiteral("cavi"));

        const QVariantList terms = Kivi::dictionaryTermsFromForest(forest);
        QCOMPARE(terms.size(), 1);
        const QVariantMap term = terms.at(0).toMap();
        QCOMPARE(term.value(QStringLiteral("canonicalWords")).toString(), QStringLiteral("Pratham"));
        QCOMPARE(term.value(QStringLiteral("category")).toString(), QStringLiteral("people"));
        QCOMPARE(term.value(QStringLiteral("usage")).toInt(), 3);
        QCOMPARE(term.value(QStringLiteral("readOnly")).toBool(), false);
        QCOMPARE(term.value(QStringLiteral("wrongForms")).toList().size(), 1);
        QCOMPARE(term.value(QStringLiteral("wrongForms")).toList().at(0).toMap().value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("pratam"));
        QCOMPARE(term.value(QStringLiteral("aliases")).toList().size(), 2);

        const QVariantList memory = Kivi::memoryItemsFromForest(forest);
        QCOMPARE(memory.size(), 2);
        const QVariantList tombstones = Kivi::memoryTombstonesFromForest(forest);
        QCOMPARE(tombstones.size(), 1);
        QCOMPARE(tombstones.at(0).toMap().value(QStringLiteral("canonicalWords")).toString(), QStringLiteral("Old"));
    }

    void privacyHelpers() {
        const QJsonObject ownerOrg{
            {QStringLiteral("org_id"), QStringLiteral("org-1")},
            {QStringLiteral("name"), QStringLiteral("Pratham's Organisation")},
            {QStringLiteral("is_default"), true},
            {QStringLiteral("role"), QStringLiteral("owner")},
        };
        const QJsonObject memberOrg{
            {QStringLiteral("org_id"), QStringLiteral("org-2")},
            {QStringLiteral("name"), QStringLiteral("Other")},
            {QStringLiteral("role"), QStringLiteral("member")},
        };
        const QJsonDocument organizations(QJsonArray{memberOrg, ownerOrg});
        const Kivi::OrgRoleInfo owner = Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-1"));
        QVERIFY(owner.known);
        QVERIFY(owner.canEdit);
        QCOMPARE(owner.orgName, QStringLiteral("Pratham's Organisation"));
        const Kivi::OrgRoleInfo member = Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-2"));
        QVERIFY(member.known);
        QVERIFY(!member.canEdit);
        QCOMPARE(member.orgName, QStringLiteral("Other"));
        const Kivi::OrgRoleInfo fallback = Kivi::orgRoleFromOrganizations(organizations, QString());
        QVERIFY(fallback.known);
        QVERIFY(fallback.canEdit);
        const Kivi::OrgRoleInfo unmatched =
            Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-missing"));
        QVERIFY(!unmatched.known);
        QVERIFY(!unmatched.canEdit);
        QVERIFY(!Kivi::orgRoleFromOrganizations(QJsonDocument(), QStringLiteral("org-1")).known);
        const QJsonObject noPolicyRemote{
            {QStringLiteral("data_retention_enabled"), true},
            {QStringLiteral("org_policy"), QJsonValue::Null},
        };
        const QJsonObject noPolicy = Kivi::normalizePrivacyState(noPolicyRemote, {});
        QCOMPARE(noPolicy.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QCOMPARE(noPolicy.value(QStringLiteral("enforceZdr")).toBool(), false);

        const QJsonObject remote{
            {QStringLiteral("privacy_mode"), false},
            {QStringLiteral("data_retention_enabled"), false},
            {QStringLiteral("zdr_active"), false},
            {QStringLiteral("enforced_by_org"), true},
            {QStringLiteral("org_policy"), QJsonObject{
                {QStringLiteral("org_id"), QStringLiteral("org-1")},
                {QStringLiteral("enforce_zdr"), false},
                {QStringLiteral("privacy_mode"), true},
                {QStringLiteral("enforce_privacy_mode"), false},
            }},
            {QStringLiteral("pending_deletion"), QJsonObject{
                {QStringLiteral("id"), QStringLiteral("del-1")},
                {QStringLiteral("user_id"), QStringLiteral("user-1")},
                {QStringLiteral("org_id"), QStringLiteral("org-1")},
                {QStringLiteral("requested_at"), QStringLiteral("2026-12-24T10:00:00Z")},
                {QStringLiteral("purge_at"), QStringLiteral("2026-12-31T10:00:00Z")},
                {QStringLiteral("status"), QStringLiteral("pending")},
            }},
        };
        const QJsonObject state = Kivi::normalizePrivacyState(remote, owner);
        QCOMPARE(state.value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("trainingOptOut")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("zdrActive")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("enforcedByOrg")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgRoleKnown")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgCanEdit")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgId")).toString(), QStringLiteral("org-1"));
        QCOMPARE(state.value(QStringLiteral("pendingDeletion")).toObject().value(QStringLiteral("id")).toString(),
                 QStringLiteral("del-1"));
        QCOMPARE(state.value(QStringLiteral("pendingDeletion")).toObject().value(QStringLiteral("purgeAt")).toString(),
                 QStringLiteral("2026-12-31T10:00:00Z"));

        const QJsonObject updated = Kivi::applyOrgPolicyUpdate(
            state, QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-1")},
                               {QStringLiteral("enforce_zdr"), true},
                               {QStringLiteral("privacy_mode"), false},
                               {QStringLiteral("enforce_privacy_mode"), true}});
        QCOMPARE(updated.value(QStringLiteral("enforceZdr")).toBool(), true);
        QCOMPARE(updated.value(QStringLiteral("trainingOptOut")).toBool(), false);
        QCOMPARE(updated.value(QStringLiteral("zdrActive")).toBool(), true);
        QCOMPARE(updated.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QJsonObject retentionOn = state;
        retentionOn.insert(QStringLiteral("dataRetentionEnabled"), true);
        retentionOn.insert(QStringLiteral("zdrActive"), false);
        const QJsonObject retentionForced = Kivi::applyOrgPolicyUpdate(
            retentionOn, QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-1")},
                                     {QStringLiteral("enforce_zdr"), true}});
        QCOMPARE(retentionForced.value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QCOMPARE(retentionForced.value(QStringLiteral("zdrActive")).toBool(), true);

        const QJsonObject deletion = Kivi::normalizeDeletionRequest(
            QJsonObject{{QStringLiteral("id"), QStringLiteral("del-2")},
                        {QStringLiteral("user_id"), QStringLiteral("u")},
                        {QStringLiteral("workspace_id"), QStringLiteral("w")},
                        {QStringLiteral("purge_at"), QStringLiteral("2027-01-01T00:00:00Z")},
                        {QStringLiteral("completed_at"), QStringLiteral("2027-01-08T00:00:00Z")},
                        {QStringLiteral("status"), QStringLiteral("cancelled")}});
        QCOMPARE(deletion.value(QStringLiteral("id")).toString(), QStringLiteral("del-2"));
        QCOMPARE(deletion.value(QStringLiteral("workspaceId")).toString(), QStringLiteral("w"));
        QCOMPARE(deletion.value(QStringLiteral("completedAt")).toString(), QStringLiteral("2027-01-08T00:00:00Z"));
        QCOMPARE(deletion.value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
        QVERIFY(Kivi::normalizeDeletionRequest(QJsonObject()).isEmpty());

        const QJsonObject retentionDisabled = Kivi::buildRetentionSettingsRequest(false);
        QCOMPARE(retentionDisabled.value(QStringLiteral("data_retention_enabled")), QJsonValue(false));
        const QJsonObject retentionEnabled = Kivi::buildRetentionSettingsRequest(true);
        QCOMPARE(retentionEnabled.value(QStringLiteral("data_retention_enabled")), QJsonValue(true));
        const QJsonObject zdrBody = Kivi::buildOrgPolicyRequest(true, std::nullopt);
        QCOMPARE(zdrBody.value(QStringLiteral("enforce_zdr")).toBool(), true);
        QVERIFY(!zdrBody.contains(QStringLiteral("privacy_mode")));
        const QJsonObject trainingBody = Kivi::buildOrgPolicyRequest(std::nullopt, true);
        QCOMPARE(trainingBody.value(QStringLiteral("privacy_mode")).toBool(), true);
        QCOMPARE(trainingBody.value(QStringLiteral("enforce_privacy_mode")).toBool(), true);
        QVERIFY(!trainingBody.contains(QStringLiteral("enforce_zdr")));
    }

    void styleHelpers() {
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("Free_Flowing")), QStringLiteral("custom"));
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("formal")), QStringLiteral("formal"));
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("anything")), QStringLiteral("standard"));
        QCOMPARE(Kivi::buildStyleCardRequest(QStringLiteral("formal")).value(QStringLiteral("active_card")).toString(),
                 QStringLiteral("formal"));
        QCOMPARE(Kivi::buildStyleRomanizeRequest(false).value(QStringLiteral("romanize")).toBool(), false);

        const QJsonObject assign = Kivi::buildStyleAppAssignmentRequest(
            QStringLiteral("com.example.App"), QStringLiteral("custom_developer"), QStringLiteral("global"));
        QCOMPARE(assign.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("com.example.App"));
        QCOMPARE(assign.value(QStringLiteral("target_persona_slug")).toString(), QStringLiteral("custom_developer"));
        QCOMPARE(assign.value(QStringLiteral("expected_persona_slug")).toString(), QStringLiteral("global"));
        const QJsonObject assignNoExpected = Kivi::buildStyleAppAssignmentRequest(
            QStringLiteral("app"), QStringLiteral("default"), QString());
        QVERIFY(!assignNoExpected.contains(QStringLiteral("expected_persona_slug")));
        QCOMPARE(assignNoExpected.value(QStringLiteral("target_persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(Kivi::buildStyleAppAssignmentRequest(QStringLiteral("app"), QStringLiteral("global"),
                                                      QStringLiteral("default"))
                     .value(QStringLiteral("expected_persona_slug")).toString(),
                 QStringLiteral("global"));

        const QJsonObject snapshot{
            {QStringLiteral("romanize"), true},
            {QStringLiteral("everywhere"), QJsonObject{
                {QStringLiteral("rules_revision"), 4},
                {QStringLiteral("rules"), QJsonArray{
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("e1")},
                                {QStringLiteral("text"), QStringLiteral("Use commas.")}},
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("e-bad")},
                                {QStringLiteral("text"), QStringLiteral("Ignore me.")},
                                {QStringLiteral("not_applied"), true}},
                }},
            }},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("sort_index"), 1},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("r1")},
                                                                           {QStringLiteral("text"), QStringLiteral("Be terse.")}}}}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                            {QStringLiteral("is_global"), true},
                            {QStringLiteral("sort_index"), 0},
                            {QStringLiteral("active_card"), QStringLiteral("standard")}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("suggested")},
                            {QStringLiteral("name"), QStringLiteral("Suggested")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("placement"), QStringLiteral("suggested")},
                            {QStringLiteral("use_count"), 9}},
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("a")},
                            {QStringLiteral("name"), QStringLiteral("Alpha")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("use_count"), 2}},
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("b")},
                            {QStringLiteral("name"), QStringLiteral("Beta")},
                            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("use_count"), 12},
                            {QStringLiteral("override"), QJsonObject{{QStringLiteral("card"), QStringLiteral("formal")}}}},
            }},
        };

        const QVariantList personas = Kivi::stylePersonasFromSnapshot(snapshot);
        QCOMPARE(personas.size(), 2);
        QCOMPARE(personas.at(0).toMap().value(QStringLiteral("slug")).toString(), QStringLiteral("global"));
        QCOMPARE(personas.at(1).toMap().value(QStringLiteral("activeCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(personas.at(1).toMap().value(QStringLiteral("rulesCount")).toInt(), 1);

        const QVariantList apps = Kivi::styleAppsFromSnapshot(snapshot);
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps.at(0).toMap().value(QStringLiteral("bundleId")).toString(), QStringLiteral("b"));
        QCOMPARE(apps.at(0).toMap().value(QStringLiteral("personaName")).toString(), QStringLiteral("Developer"));
        QVERIFY(apps.at(0).toMap().value(QStringLiteral("hasOwnStyle")).toBool());
        QCOMPARE(apps.at(1).toMap().value(QStringLiteral("personaName")).toString(), QStringLiteral("Other Apps"));
        QVERIFY(!apps.at(1).toMap().value(QStringLiteral("hasOwnStyle")).toBool());

        const QJsonObject cardUpdated = Kivi::applyStylePersonaResponse(
            snapshot, QStringLiteral("global"),
            QJsonObject{{QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                        {QStringLiteral("active_card"), QStringLiteral("custom")}});
        QCOMPARE(Kivi::stylePersonasFromSnapshot(cardUpdated).at(0).toMap()
                     .value(QStringLiteral("activeCard")).toString(),
                 QStringLiteral("custom"));
        const QJsonObject assigned = Kivi::applyStyleAppAssignment(
            cardUpdated, QJsonObject{{QStringLiteral("persona_slug"), QStringLiteral("custom_developer")}},
            QStringLiteral("A"), QStringLiteral("custom_developer"));
        const QVariantList assignedApps = Kivi::styleAppsFromSnapshot(assigned);
        bool foundApp = false;
        for (const QVariant &entry : assignedApps) {
            const QVariantMap app = entry.toMap();
            if (app.value(QStringLiteral("bundleId")).toString() == QStringLiteral("a")) {
                foundApp = true;
                QCOMPARE(app.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));
                QCOMPARE(app.value(QStringLiteral("placement")).toString(), QStringLiteral("assigned"));
            }
        }
        QVERIFY(foundApp);
        QCOMPARE(Kivi::applyStyleRomanize(snapshot, false).value(QStringLiteral("romanize")).toBool(), false);

        const QVariantList everywhere = Kivi::styleEverywhereRulesFromSnapshot(snapshot);
        QCOMPARE(everywhere.size(), 1);
        QCOMPARE(everywhere.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Use commas."));
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(snapshot), 4);
        const QJsonArray ruleInput{QJsonObject{{QStringLiteral("text"), QStringLiteral("Use commas.")}}};
        const QJsonObject ruleRequest = Kivi::buildStyleRulesRequest(ruleInput, 4, true);
        QCOMPARE(ruleRequest.value(QStringLiteral("scope")).toString(), QStringLiteral("everywhere"));
        QCOMPARE(ruleRequest.value(QStringLiteral("base_revision")).toInt(), 4);
        QVERIFY(!Kivi::buildStyleRulesRequest(ruleInput, 4, false).contains(QStringLiteral("base_revision")));
        const QJsonObject ruleResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 5},
            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("e2")},
                                                             {QStringLiteral("text"), QStringLiteral("New rule.")}}}},
        };
        const QJsonObject rulesUpdated = Kivi::applyStyleRulesResponse(snapshot, ruleResponse, ruleInput, 4);
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(rulesUpdated), 5);
        QCOMPARE(Kivi::styleEverywhereRulesFromSnapshot(rulesUpdated).at(0).toMap()
                     .value(QStringLiteral("text")).toString(),
                 QStringLiteral("New rule."));
    }

    void styleScopedHelpers() {
        const QJsonObject snapshot{
            {QStringLiteral("everywhere"),
             QJsonObject{
                 {QStringLiteral("rules_revision"), 2},
                 {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("e1")},
                                                                  {QStringLiteral("text"), QStringLiteral("Global rule.")}}}},
             }},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                            {QStringLiteral("is_global"), true},
                            {QStringLiteral("sort_index"), 0},
                            {QStringLiteral("active_card"), QStringLiteral("standard")},
                            {QStringLiteral("rules_revision"), 3},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("g1")},
                                                                             {QStringLiteral("text"), QStringLiteral("Other Apps rule.")}}}}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("sort_index"), 1},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules_revision"), 4},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("d1")},
                                                                             {QStringLiteral("text"), QStringLiteral("Developer rule.")}}}}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                    {QStringLiteral("name"), QStringLiteral("Example")},
                    {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                    {QStringLiteral("placement"), QStringLiteral("assigned")},
                    {QStringLiteral("use_count"), 3},
                    {QStringLiteral("override"),
                     QJsonObject{
                         {QStringLiteral("card"), QStringLiteral("Free_Flowing")},
                         {QStringLiteral("rules_raw"), QStringLiteral("Keep it short")},
                         {QStringLiteral("rules_compiled"), QStringLiteral("Keep it short.")},
                         {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                     }},
                    {QStringLiteral("rules_revision"), 8},
                    {QStringLiteral("rules"),
                     QJsonArray{
                         QJsonObject{{QStringLiteral("id"), QStringLiteral("a1")},
                                     {QStringLiteral("text"), QStringLiteral("Own rule.")}},
                         QJsonObject{{QStringLiteral("id"), QStringLiteral("a-bad")},
                                     {QStringLiteral("text"), QStringLiteral("Rejected.")},
                                     {QStringLiteral("applied"), false},
                                     {QStringLiteral("not_applied"), true}},
                     }},
                    {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1"), QStringLiteral("d1")}},
                },
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("suggested")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("placement"), QStringLiteral("suggested")}},
            }},
        };

        const QVariantList apps = Kivi::styleAppsFromSnapshot(snapshot);
        QCOMPARE(apps.size(), 1);
        const QVariantMap app = apps.at(0).toMap();
        QCOMPARE(app.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(app.value(QStringLiteral("effectiveCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(app.value(QStringLiteral("personaCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(app.value(QStringLiteral("overrideRulesRaw")).toString(), QStringLiteral("Keep it short"));
        QCOMPARE(app.value(QStringLiteral("overrideRulesCompiled")).toString(), QStringLiteral("Keep it short."));
        QCOMPARE(app.value(QStringLiteral("rulesRevision")).toInt(), 8);
        QCOMPARE(app.value(QStringLiteral("excludedRuleIds")).toList().size(), 2);
        QCOMPARE(app.value(QStringLiteral("rules")).toList().size(), 1);
        QCOMPARE(app.value(QStringLiteral("rulesCount")).toInt(), 1);
        QVERIFY(app.value(QStringLiteral("hasOwnStyle")).toBool());
        QVERIFY(app.value(QStringLiteral("hasOwnTone")).toBool());
        QVERIFY(app.value(QStringLiteral("hasOwnRules")).toBool());
        const QVariantMap override = app.value(QStringLiteral("override")).toMap();
        QCOMPARE(override.value(QStringLiteral("card")).toString(), QStringLiteral("custom"));
        QCOMPARE(override.value(QStringLiteral("rulesRaw")).toString(), QStringLiteral("Keep it short"));
        QCOMPARE(override.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        QCOMPARE(Kivi::normalizeStyleRuleScope(QStringLiteral("Persona")), QStringLiteral("persona"));
        QCOMPARE(Kivi::normalizeStyleRuleScope(QStringLiteral("apps")), QStringLiteral("everywhere"));
        QCOMPARE(Kivi::normalizeStylePersonaSlug(QStringLiteral("default")), QStringLiteral("global"));

        const QJsonObject tone = Kivi::buildStyleAppOverrideRequest(QStringLiteral("com.example.App"),
                                                                    QStringLiteral("default"),
                                                                    QStringLiteral("Free_Flowing"));
        QCOMPARE(tone.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("com.example.App"));
        QCOMPARE(tone.value(QStringLiteral("persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(tone.value(QStringLiteral("active_card")).toString(), QStringLiteral("custom"));
        QCOMPARE(Kivi::buildStyleAppUndoResetRequest(QStringLiteral("com.example.App"))
                     .value(QStringLiteral("bundle_id")).toString(),
                 QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::buildStyleAppApplyToStyleRequest(QStringLiteral("com.example.App"))
                     .value(QStringLiteral("app_bundle_id")).toString(),
                 QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::styleAppResetPath(QStringLiteral("com.example.App")),
                 QStringLiteral("v2/persona-styles/app?app_bundle_id=com.example.App"));

        const QJsonArray rules{QJsonObject{{QStringLiteral("text"), QStringLiteral("Write short.")}}};
        const QJsonObject personaRules =
            Kivi::buildStyleRulesRequest(rules, 4, true, QStringLiteral("persona"), QStringLiteral("default"), QString());
        QCOMPARE(personaRules.value(QStringLiteral("scope")).toString(), QStringLiteral("persona"));
        QCOMPARE(personaRules.value(QStringLiteral("persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(personaRules.value(QStringLiteral("base_revision")).toInt(), 4);
        QVERIFY(!personaRules.contains(QStringLiteral("bundle_id")));
        const QJsonObject appRules = Kivi::buildStyleRulesRequest(
            rules, 8, false, QStringLiteral("app"), QString(), QStringLiteral("com.example.App"),
            QJsonArray{QStringLiteral("g1")});
        QCOMPARE(appRules.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QCOMPARE(appRules.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("com.example.App"));
        QVERIFY(!appRules.contains(QStringLiteral("base_revision")));
        QCOMPARE(appRules.value(QStringLiteral("excluded_rule_ids")).toArray().at(0).toString(), QStringLiteral("g1"));
        const QJsonObject appRulesWithoutExcluded = Kivi::buildStyleRulesRequest(
            rules, 8, true, QStringLiteral("app"), QString(), QStringLiteral("com.example.App"));
        QVERIFY(!appRulesWithoutExcluded.contains(QStringLiteral("excluded_rule_ids")));

        const QJsonObject appSnapshot{
            {QStringLiteral("apps"),
             QJsonArray{QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                                    {QStringLiteral("persona_slug"), QStringLiteral("global")},
                                    {QStringLiteral("placement"), QStringLiteral("assigned")},
                                    {QStringLiteral("use_count"), 1}}}},
        };
        const QJsonObject appResponse{
            {QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
            {QStringLiteral("placement"), QStringLiteral("assigned")},
            {QStringLiteral("use_count"), 4},
            {QStringLiteral("last_seen_at"), QStringLiteral("2026-01-01T00:00:00Z")},
            {QStringLiteral("override"),
             QJsonObject{
                 {QStringLiteral("card"), QStringLiteral("formal")},
                 {QStringLiteral("rules_raw"), QStringLiteral("Be brief.")},
                 {QStringLiteral("rules_compiled"), QStringLiteral("Be brief.")},
                 {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
             }},
            {QStringLiteral("rules"),
             QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("a1")},
                                    {QStringLiteral("text"), QStringLiteral("Own rule.")}}}},
            {QStringLiteral("rules_revision"), 9},
            {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1")}},
        };
        const QJsonObject appMerged = Kivi::applyStyleAppOverride(appSnapshot, appResponse,
                                                                 QStringLiteral("com.example.App"));
        const QVariantMap mergedApp = Kivi::styleAppsFromSnapshot(appMerged).at(0).toMap();
        QCOMPARE(mergedApp.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(mergedApp.value(QStringLiteral("effectiveCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(mergedApp.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));
        QCOMPARE(mergedApp.value(QStringLiteral("rulesRevision")).toInt(), 9);
        QCOMPARE(mergedApp.value(QStringLiteral("excludedRuleIds")).toList().size(), 1);
        QVERIFY(mergedApp.value(QStringLiteral("hasOwnStyle")).toBool());

        const QJsonObject wrappedApp = Kivi::applyStyleAppOverride(
            appSnapshot, QJsonObject{{QStringLiteral("saved"), true}, {QStringLiteral("app"), appResponse}},
            QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::styleAppsFromSnapshot(wrappedApp).at(0).toMap()
                     .value(QStringLiteral("overrideCard")).toString(),
                 QStringLiteral("formal"));

        const QJsonObject fallbackApp = Kivi::applyStyleAppOverride(
            appSnapshot, QJsonObject{{QStringLiteral("saved"), true}}, QStringLiteral("com.example.App"),
            QStringLiteral("custom_developer"), QStringLiteral("Free_Flowing"));
        const QVariantMap fallbackMap = Kivi::styleAppsFromSnapshot(fallbackApp).at(0).toMap();
        QCOMPARE(fallbackMap.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(fallbackMap.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        const QJsonObject reset = Kivi::applyStyleAppReset(appMerged, QStringLiteral("com.example.App"));
        const QVariantMap resetMap = Kivi::styleAppsFromSnapshot(reset).at(0).toMap();
        QVERIFY(!resetMap.value(QStringLiteral("hasOwnStyle")).toBool());
        QVERIFY(resetMap.value(QStringLiteral("overrideCard")).toString().isEmpty());
        QCOMPARE(resetMap.value(QStringLiteral("rules")).toList().size(), 0);
        QCOMPARE(resetMap.value(QStringLiteral("excludedRuleIds")).toList().size(), 0);
        QCOMPARE(resetMap.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        const QJsonObject scopedSnapshot{
            {QStringLiteral("everywhere"), QJsonObject{{QStringLiteral("rules_revision"), 2}, {QStringLiteral("rules"), QJsonArray{}}}},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("active_card"), QStringLiteral("standard")},
                            {QStringLiteral("rules_revision"), 3}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules_revision"), 4}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("placement"), QStringLiteral("assigned")},
                            {QStringLiteral("rules_revision"), 8},
                            {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1")}}},
            }},
        };
        const QJsonArray personaRuleList{
            QJsonObject{{QStringLiteral("id"), QStringLiteral("d2")}, {QStringLiteral("text"), QStringLiteral("Persona rule.")}}};
        const QJsonObject personaResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 5},
            {QStringLiteral("rules"), personaRuleList},
            {QStringLiteral("persona"),
             QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                         {QStringLiteral("display_name"), QStringLiteral("Developer")},
                         {QStringLiteral("active_card"), QStringLiteral("formal")},
                         {QStringLiteral("rules_revision"), 5},
                         {QStringLiteral("rules"), personaRuleList}}},
        };
        const QJsonObject personaUpdated = Kivi::applyStyleRulesResponse(
            scopedSnapshot, personaResponse, rules, 4, QStringLiteral("persona"), QStringLiteral("custom_developer"),
            QString());
        bool foundDeveloper = false;
        for (const QVariant &entry : Kivi::stylePersonasFromSnapshot(personaUpdated)) {
            const QVariantMap persona = entry.toMap();
            if (persona.value(QStringLiteral("slug")).toString() != QStringLiteral("custom_developer"))
                continue;
            foundDeveloper = true;
            QCOMPARE(persona.value(QStringLiteral("rulesRevision")).toInt(), 5);
            QCOMPARE(persona.value(QStringLiteral("rules")).toList().at(0).toMap()
                         .value(QStringLiteral("text")).toString(),
                     QStringLiteral("Persona rule."));
        }
        QVERIFY(foundDeveloper);
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(personaUpdated), 2);

        const QJsonObject appRuleResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 9},
            {QStringLiteral("rules"),
             QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("a2")},
                                    {QStringLiteral("text"), QStringLiteral("App rule.")}}}},
        };
        const QJsonObject appRulesUpdated = Kivi::applyStyleRulesResponse(
            scopedSnapshot, appRuleResponse, rules, 8, QStringLiteral("app"), QString(),
            QStringLiteral("com.example.App"), QJsonArray{QStringLiteral("g1"), QStringLiteral("g2")});
        const QVariantMap updatedApp = Kivi::styleAppsFromSnapshot(appRulesUpdated).at(0).toMap();
        QCOMPARE(updatedApp.value(QStringLiteral("rulesRevision")).toInt(), 9);
        QCOMPARE(updatedApp.value(QStringLiteral("rules")).toList().at(0).toMap()
                     .value(QStringLiteral("text")).toString(),
                 QStringLiteral("App rule."));
        QCOMPARE(updatedApp.value(QStringLiteral("excludedRuleIds")).toList().size(), 2);
    }

    void kiviApiRequestsAndAuthRefresh() {
        FakeJsonServer server;
        KiviApi api(
            [](KiviApi::BearerCallback callback) {
                callback(true, QStringLiteral("test-token"), QString());
            },
            [](KiviApi::BearerCallback callback) {
                callback(true, QStringLiteral("refreshed-token"), QString());
            });
        api.setBaseUrl(server.url());

        bool done = false;
        bool ok = false;
        int status = 0;
        QJsonObject json;
        QString error;
        auto reset = [&] {
            done = false;
            ok = false;
            status = 0;
            json = QJsonObject();
            error.clear();
        };
        auto capture = [&](bool ok_, int status_, const QJsonObject &json_, const QString &error_) {
            done = true;
            ok = ok_;
            status = status_;
            json = json_;
            error = error_;
        };

        server.respond = [](const FakeJsonServer::Request &) {
            return FakeJsonServer::Response{
                200,
                QByteArray(R"({"shortcuts":[{"id":"s1","trigger":"my email"}],"active_count":1,"active_limit":25,"has_more":false})")};
        };
        api.get(QStringLiteral("v1/spoken-shortcuts?limit=100"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 200);
        QCOMPARE(json.value(QStringLiteral("shortcuts")).toArray().size(), 1);
        QCOMPARE(json.value(QStringLiteral("active_count")).toInt(), 1);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("GET"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts?limit=100"));
        QCOMPARE(server.requests.at(0).headers.value("authorization"), QByteArray("Bearer test-token"));

        server.requests.clear();
        server.respond = [](const FakeJsonServer::Request &request) {
            if (request.headers.value("authorization") == "Bearer stale")
                return FakeJsonServer::Response{401, QByteArray(R"({"error":"expired"})")};
            return FakeJsonServer::Response{200, QByteArray(R"({"ok":true})")};
        };
        KiviApi retry(
            [](KiviApi::BearerCallback callback) { callback(true, QStringLiteral("stale"), QString()); },
            [](KiviApi::BearerCallback callback) { callback(true, QStringLiteral("fresh"), QString()); });
        retry.setBaseUrl(server.url());
        reset();
        retry.get(QStringLiteral("v1/ping"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(server.requests.at(0).headers.value("authorization"), QByteArray("Bearer stale"));
        QCOMPARE(server.requests.at(1).headers.value("authorization"), QByteArray("Bearer fresh"));

        server.requests.clear();
        server.respond = [](const FakeJsonServer::Request &request) {
            return FakeJsonServer::Response{
                request.method == "DELETE" ? 204 : 200,
                request.method == "DELETE" ? QByteArray() : QByteArray(R"({"id":"s1"})")};
        };
        reset();
        api.post(QStringLiteral("v1/spoken-shortcuts"),
                 QJsonObject{{QStringLiteral("creation_id"), QStringLiteral("c1")},
                             {QStringLiteral("trigger"), QStringLiteral("my email")},
                             {QStringLiteral("replacement"), QStringLiteral("me@example.com")}},
                 capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 200);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("POST"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts"));
        QCOMPARE(server.requests.at(0).headers.value("content-type"), QByteArray("application/json"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body)
                     .object()
                     .value(QStringLiteral("creation_id"))
                     .toString(),
                 QStringLiteral("c1"));

        server.requests.clear();
        reset();
        api.patch(QStringLiteral("v1/spoken-shortcuts/s1"),
                  QJsonObject{{QStringLiteral("trigger"), QStringLiteral("work email")}}, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("PATCH"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts/s1"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body)
                     .object()
                     .value(QStringLiteral("trigger"))
                     .toString(),
                 QStringLiteral("work email"));

        server.requests.clear();
        reset();
        api.del(QStringLiteral("v1/spoken-shortcuts/s1"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 204);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("DELETE"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts/s1"));
        QVERIFY(server.requests.at(0).body.isEmpty());

        server.requests.clear();
        reset();
        server.respond = [](const FakeJsonServer::Request &) {
            return FakeJsonServer::Response{400, QByteArray(R"({"error":"triggers max out at 120 characters"})")};
        };
        api.get(QStringLiteral("v1/spoken-shortcuts"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(!ok);
        QCOMPARE(status, 400);
        QCOMPARE(error, QStringLiteral("triggers max out at 120 characters"));
    }

    void historyRoundTrip() {
        QTemporaryDir dir;
        HistoryStore store(dir.path() + "/history.sqlite");
        QVERIFY(store.isValid());
        QCOMPARE(store.count(), 0);

        TakeRecord first;
        first.id = QStringLiteral("a");
        first.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:00:00.000Z"), Qt::ISODateWithMs);
        first.rawText = QStringLiteral("um hello");
        first.formattedText = QStringLiteral("hello world");
        first.appName = QStringLiteral("Slack");
        first.durationMs = 1200;

        TakeRecord second = first;
        second.id = QStringLiteral("b");
        second.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:01:00.000Z"), Qt::ISODateWithMs);
        second.formattedText = QStringLiteral("namaste");
        second.rawText = QStringLiteral("namaste");

        QVERIFY(store.add(first));
        QVERIFY(store.add(second));
        QCOMPARE(store.count(), 2);
        const QVariantList rows = store.list();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("b"));
        QCOMPARE(rows[1].toMap().value(QStringLiteral("formatted_text")).toString(), QStringLiteral("hello world"));
        const QVariantList found = store.list(10, QStringLiteral("namaste"));
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("b"));
        QVERIFY(store.remove(QStringLiteral("b")));
        QCOMPARE(store.count(), 1);
        QVERIFY(store.clear());
        QCOMPARE(store.count(), 0);
    }

    void dictationWithUnknownWindowStillSendsAppContext() {
        QWebSocketServer server(QStringLiteral("kivi-no-window"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.bearer = QStringLiteral("test-token");

        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QJsonObject context;

        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            QObject::connect(ws, &QWebSocket::textMessageReceived, &session, [&](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                if (object.value(QStringLiteral("type")).toString() == QLatin1String("context"))
                    context = object;
            });
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-1\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
        });

        session.start();
        QTRY_VERIFY(!context.isEmpty());
        session.cancel(QStringLiteral("test"));

        QCOMPARE(context.value(QStringLiteral("app_context")).toObject(),
                 (QJsonObject{{QStringLiteral("app_name"), QStringLiteral("Kivi")},
                              {QStringLiteral("bundle_id"), QStringLiteral("kivi")}}));
        QCOMPARE(context.value(QStringLiteral("frontmost_app")).toString(), QStringLiteral("Kivi"));
    }

    void dictionaryAddSavesTheWrongFormWithTheWord() {
        QTemporaryDir dir;
        ScopedEnv configEnv("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8());
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv runtimeEnv("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");
        QVERIFY(QDir().mkpath(dir.path() + "/data"));
        QVERIFY(write(dir.path() + "/data/session.json",
                      QJsonDocument(QJsonObject{
                                        {QStringLiteral("sessionToken"), QStringLiteral("session-token")},
                                        {QStringLiteral("orgJwt"), QStringLiteral("org-jwt")},
                                        {QStringLiteral("orgJwtExpires"),
                                         QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODateWithMs)},
                                        {QStringLiteral("userId"), QStringLiteral("user-1")},
                                    })
                          .toJson()));

        FakeJsonServer server;
        server.respond = [](const FakeJsonServer::Request &request) {
            FakeJsonServer::Response response;
            if (!request.path.startsWith("/v1/memory-forest")) {
                response.status = 500;
                return response;
            }
            response.body = R"({"scope_catalog":[{"id":"scope-1","scope_type":"everywhere"}],"trees":[]})";
            return response;
        };
        KiviDaemon daemon;
        daemon.setApiBaseUrlForTests(server.url());
        QVERIFY(daemon.listen());

        Translator translator(dir.path() + "/language");
        Theme theme(dir.path() + "/theme");
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.memoryLoading()
                                     && std::any_of(server.requests.cbegin(), server.requests.cend(),
                                                    [](const FakeJsonServer::Request &request) {
                                                        return request.path.startsWith("/v1/memory-forest");
                                                    }),
                                 2000);

        auto *word = item(window->contentItem(), QStringLiteral("dictionaryWordField"));
        auto *wrongForm = item(window->contentItem(), QStringLiteral("dictionaryAliasField"));
        auto *submit = item(window->contentItem(), QStringLiteral("dictionarySubmitButton"));
        QVERIFY(word && wrongForm && submit);
        QTRY_VERIFY_WITH_TIMEOUT(wrongForm->isVisible(), 2000);
        word->setProperty("text", QStringLiteral("Quorvyn"));
        wrongForm->setProperty("text", QStringLiteral("Corvin"));
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));

        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(server.requests.cbegin(), server.requests.cend(),
                                             [](const FakeJsonServer::Request &request) {
                                                 return request.method == "POST";
                                             }),
                                 3000);
        const QJsonObject created = QJsonDocument::fromJson(server.requests.last().body).object();
        QCOMPARE(created.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Quorvyn"));
        QCOMPARE(created.value(QStringLiteral("heard_aliases")).toArray().at(0).toObject()
                     .value(QStringLiteral("heard_form")).toString(),
                 QStringLiteral("Corvin"));
        QTRY_COMPARE_WITH_TIMEOUT(wrongForm->property("text").toString(), QString(), 2000);
    }

    void rejectedItemEditsReportOnTheirOwnPage() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);

        backend.updateShortcut(QStringLiteral("s1"), QString(121, QLatin1Char('a')), QStringLiteral("x"), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.shortcutsLoading(), 2000);
        QVERIFY(!backend.shortcutsError().isEmpty());
        QCOMPARE(backend.error(), QString());

        backend.updateDictionaryTerm(QStringLiteral("obj-1"), QString(), QString(), QStringLiteral("other"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.memoryLoading(), 2000);
        QCOMPARE(backend.memoryError(), QStringLiteral("Add a word or name first."));
        QCOMPARE(backend.error(), QString());
    }

    void daemonAnswersItemCommandsWithTheRequestId() {
        DaemonHarness app;
        QVERIFY(app.start());
        QJsonObject response;
        QVERIFY(app.call(QStringLiteral("history_delete"), {{"id", "take-1"}, {"requestId", 7}}, &response));
        QCOMPARE(response.value(QStringLiteral("id")).toInt(), 7);
        QVERIFY(app.call(QStringLiteral("history_delete"), {{"id", "take-1"}}, &response));
        QCOMPARE(response.value(QStringLiteral("id")).toString(), QStringLiteral("take-1"));
    }

    void itemEditFinishesAgainstDaemonWithoutRequestIds() {
        QTemporaryDir dir;
        const QString socketPath = dir.path() + "/control.sock";
        ScopedEnv socketEnv("KIVI_SOCKET_PATH", socketPath.toUtf8());
        QLocalServer daemon;
        QVERIFY(daemon.listen(socketPath));
        Backend backend;
        QSignalSpy finished(&backend, &Backend::requestFinished);
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected() && daemon.hasPendingConnections(), 2000);
        QLocalSocket *app = daemon.nextPendingConnection();

        const int requestId = backend.updateShortcut(QStringLiteral("s1"), QStringLiteral("sign off"),
                                                     QStringLiteral("Regards"), QString());
        app->write("{\"id\":\"s1\",\"ok\":true,\"result\":{}}\n");

        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 2000);
        QCOMPARE(finished.first().at(0).toInt(), requestId);
    }

    void supersededSaveReplyKeepsPendingForm() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response;
            response.hold = request.method == "PATCH";
            return response;
        };
        QVERIFY(app.start());

        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        QTRY_VERIFY_WITH_TIMEOUT(ui.backend.signedIn(), 2000);
        ui.window->setProperty("page", 3);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.backend.shortcutsLoading(), 4000);

        auto *form = item(ui.window->contentItem(), QStringLiteral("shortcutsPage"));
        QVERIFY(form);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("item-1")},
            {QStringLiteral("trigger"), QStringLiteral("my sign off")},
            {QStringLiteral("replacement"), QStringLiteral("Regards")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 1, 2000);
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 2, 2000);

        QSignalSpy finished(&ui.backend, &Backend::requestFinished);
        app.sarvam.held.takeFirst()();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));

        app.sarvam.release();
        QTRY_COMPARE_WITH_TIMEOUT(form->property("editingId").toString(), QString(), 4000);
    }

    void unrelatedRefreshKeepsPendingForm_data() {
        QTest::addColumn<int>("page");
        QTest::addColumn<QString>("pageName");
        QTest::addColumn<QString>("action");
        QTest::addColumn<int>("status");

        for (const int status : {200, 500}) {
            const QByteArray end = status == 200 ? " saved" : " rejected";
            QTest::newRow(("shortcut" + end).constData()) << 3 << "shortcutsPage" << "submitForm" << status;
            QTest::newRow(("word" + end).constData()) << 4 << "dictionaryPage" << "submitForm" << status;
            QTest::newRow(("wrong form" + end).constData()) << 4 << "dictionaryPage" << "addAlias" << status;
        }
    }

    void unrelatedRefreshKeepsPendingForm() {
        QFETCH(int, page);
        QFETCH(QString, pageName);
        QFETCH(QString, action);
        QFETCH(int, status);

        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray heldPath;
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            FakeSarvam::Response response;
            if (request.method != "GET"
                && (request.path.startsWith("/v1/spoken-shortcuts") || request.path.startsWith("/v1/memory-forest"))) {
                response.status = status;
                response.hold = true;
                heldPath = request.path;
            }
            return response;
        };
        QVERIFY(app.start());

        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        Backend &backend = ui.backend;
        QQuickWindow *window = ui.window;
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);
        window->setProperty("page", page);
        auto loading = [&] { return page == 3 ? backend.shortcutsLoading() : backend.memoryLoading(); };
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);

        auto *form = item(window->contentItem(), pageName);
        auto *wrongForm = item(window->contentItem(), QStringLiteral("dictionaryAliasField"));
        QVERIFY(form && wrongForm);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("item-1")},
            {QStringLiteral("trigger"), QStringLiteral("my sign off")},
            {QStringLiteral("replacement"), QStringLiteral("Regards")},
            {QStringLiteral("canonicalWords"), QStringLiteral("Quorvyn")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        if (action == QLatin1String("addAlias"))
            wrongForm->setProperty("text", QStringLiteral("Corvin"));
        QVERIFY(QMetaObject::invokeMethod(form, action.toLatin1().constData()));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 1, 2000);
        QVERIFY(heldPath.contains("/item-1"));

        window->setProperty("page", 0);
        window->setProperty("page", page);
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));
        if (action == QLatin1String("addAlias"))
            QCOMPARE(wrongForm->property("text").toString(), QStringLiteral("Corvin"));

        app.sarvam.release();
        const bool accepted = status == 200;
        auto error = [&] { return page == 3 ? backend.shortcutsError() : backend.memoryError(); };
        QTRY_COMPARE_WITH_TIMEOUT(error().isEmpty(), accepted, 2000);
        QTest::qWait(100); // the reply follows the event that carries the error
        if (action == QLatin1String("addAlias")) {
            QTRY_COMPARE_WITH_TIMEOUT(wrongForm->property("text").toString(),
                                      accepted ? QString() : QStringLiteral("Corvin"), 2000);
        } else {
            QTRY_COMPARE_WITH_TIMEOUT(form->property("editingId").toString(),
                                      accepted ? QString() : QStringLiteral("item-1"), 2000);
        }
    }

    void dictationAgainstFakeServer() {
        QWebSocketServer server(QStringLiteral("kivi-test"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.bearer = QStringLiteral("test-token");
        config.timezone = QStringLiteral("Asia/Kolkata");
        config.languageHint = QStringLiteral("hi-IN");
        config.stylePreset = QStringLiteral("casual");
        config.appName = QStringLiteral("Test App");
        config.appClass = QStringLiteral("test-app");
        config.windowTitle = QStringLiteral("Test Window");

        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QSignalSpy finalSpy(&session, &DictationSession::finalReceived);
        QSignalSpy failedSpy(&session, &DictationSession::failed);

        QStringList headers;
        QStringList packetProblems;
        QByteArray receivedPcm;
        QJsonObject manifest;
        bool sawContext = false;
        bool sawEos = false;
        quint64 expectedSequence = 0;
        QString takeIdText;

        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            const QNetworkRequest request = ws->request();
            headers << QString::fromLatin1(request.rawHeader("Authorization"))
                    << QString::fromLatin1(request.rawHeader("X-Client-Platform"))
                    << QString::fromLatin1(request.rawHeader("X-Client-Version"))
                    << QString::fromLatin1(request.rawHeader("X-Client-Build"))
                    << QString::fromLatin1(request.rawHeader("X-Client-Timezone"));
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-1\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));

            QObject::connect(ws, &QWebSocket::textMessageReceived, &session, [&, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    sawContext = true;
                    takeIdText = object.value(QStringLiteral("client_take_id")).toString();
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-1\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    sawEos = true;
                    manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    const QByteArray sha = QCryptographicHash::hash(receivedPcm, QCryptographicHash::Sha256).toHex();
                    const bool valid = manifest.value(QStringLiteral("socket_generation")).toInt() == 1
                                       && manifest.value(QStringLiteral("frame_count")).toInt()
                                              == receivedPcm.size() / Kivi::kFrameBytes
                                       && manifest.value(QStringLiteral("pcm_byte_count")).toInt() == receivedPcm.size()
                                       && manifest.value(QStringLiteral("final_frame_sequence")).toInt()
                                              == receivedPcm.size() / Kivi::kFrameBytes - 1
                                       && manifest.value(QStringLiteral("pcm_sha256")).toString().toLatin1() == sha;
                    const QJsonObject complete{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    };
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(complete).toJson(QJsonDocument::Compact)));
                    if (valid) {
                        const QJsonObject finalObject{
                            {QStringLiteral("type"), QStringLiteral("final")},
                            {QStringLiteral("formatted_text"), QStringLiteral("Namaste, duniya!")},
                            {QStringLiteral("raw_transcript"), QStringLiteral("namaste duniya")},
                            {QStringLiteral("resolved_persona"), QStringLiteral("personal")},
                            {QStringLiteral("resolved_preset"), QStringLiteral("casual")},
                        };
                        ws->sendTextMessage(QString::fromUtf8(QJsonDocument(finalObject).toJson(QJsonDocument::Compact)));
                    }
                }
            });

            QObject::connect(ws, &QWebSocket::binaryMessageReceived, &session, [&, ws](const QByteArray &packet) {
                if (!packet.startsWith("KAF1") || packet.size() < 34) {
                    packetProblems << QStringLiteral("bad magic or size");
                    return;
                }
                const QByteArray guid = packet.mid(4, 16);
                const quint32 generation = qFromBigEndian<quint32>(packet.constData() + 20);
                const quint64 first = qFromBigEndian<quint64>(packet.constData() + 24);
                const quint16 frames = qFromBigEndian<quint16>(packet.constData() + 32);
                const QByteArray payload = packet.mid(34);
                if (generation != 1)
                    packetProblems << QStringLiteral("wrong generation");
                if (first != expectedSequence)
                    packetProblems << QStringLiteral("sequence gap");
                if (frames == 0 || frames > 256 || payload.size() != frames * Kivi::kFrameBytes)
                    packetProblems << QStringLiteral("bad frame count");
                if (takeIdText.isEmpty() || guid != QUuid::fromString(takeIdText).toRfc4122())
                    packetProblems << QStringLiteral("wrong take id");
                expectedSequence += frames;
                receivedPcm.append(payload);
            });
        });

        session.start();
        QVERIFY(capture.started);
        capture.feed(QByteArray(1500, 'a')); // two frames and 220 bytes left over
        capture.feed(QByteArray(500, 'b'));  // one frame and 80 bytes left over
        session.stop();
        QVERIFY(capture.stopped);

        QTRY_VERIFY_WITH_TIMEOUT(finalSpy.count() + failedSpy.count() >= 1, 5000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(session.errorMessage()));
        QCOMPARE(finalSpy.count(), 1);
        QCOMPARE(finalSpy.first().at(0).toString(), QStringLiteral("Namaste, duniya!"));
        QCOMPARE(finalSpy.first().at(1).toString(), QStringLiteral("namaste duniya"));
        QCOMPARE(finalSpy.first().at(2).toString(), QStringLiteral("personal"));
        QCOMPARE(finalSpy.first().at(3).toString(), QStringLiteral("casual"));

        QVERIFY(sawContext);
        QVERIFY(sawEos);
        QVERIFY2(packetProblems.isEmpty(), qPrintable(packetProblems.join(QStringLiteral(", "))));
        QCOMPARE(manifest.value(QStringLiteral("frame_count")).toInt(), 4);
        QCOMPARE(receivedPcm.size(), 4 * Kivi::kFrameBytes);
        QCOMPARE(manifest.value(QStringLiteral("pcm_sha256")).toString().toLatin1(),
                 QCryptographicHash::hash(receivedPcm, QCryptographicHash::Sha256).toHex());

        QCOMPARE(headers.size(), 5);
        QCOMPARE(headers.at(0), QStringLiteral("Bearer test-token"));
        QCOMPARE(headers.at(1), QStringLiteral("windows"));
        QCOMPARE(headers.at(2), QStringLiteral("1.9.9"));
        QCOMPARE(headers.at(3), QStringLiteral("f3b93a688b94"));
        QCOMPARE(headers.at(4), QStringLiteral("Asia/Kolkata"));
    }

    void daemonControlAndWindow() {
        QTemporaryDir dir;
        ScopedEnv configEnv("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8());
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv runtimeEnv("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8());
        ScopedEnv socketEnv("KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8());

        KiviDaemon daemon;
        QVERIFY(daemon.listen());

        bool ok = false;
        QJsonObject response = KiviControl::requestSync(QStringLiteral("status"), {}, &ok, 1500);
        QVERIFY2(ok, qPrintable(response.value(QStringLiteral("error")).toString()));
        QJsonObject state = response.value(QStringLiteral("result")).toObject();
        QVERIFY(!state.value(QStringLiteral("signedIn")).toBool());
        QCOMPARE(state.value(QStringLiteral("phase")).toString(), QStringLiteral("idle"));

        const QJsonObject settings{
            {QStringLiteral("languageHint"), QStringLiteral("hi-IN")},
            {QStringLiteral("appearance"), QStringLiteral("light")},
            {QStringLiteral("incognito"), true},
            {QStringLiteral("idleTimeoutSecs"), 300},
            {QStringLiteral("pillVisibility"), QStringLiteral("auto")},
            {QStringLiteral("pillPosition"), QStringLiteral("top")},
            {QStringLiteral("pillScale"), 1.5},
            {QStringLiteral("sounds"), false},
            {QStringLiteral("autoPaste"), false},
            {QStringLiteral("voiceSendEnabled"), true},
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("Send now!")},
            {QStringLiteral("voiceSendAutoStop"), false},
            {QStringLiteral("voiceSendPressEnter"), false},
            {QStringLiteral("voiceSendAllowTerminals"), true},
            {QStringLiteral("voiceSendAllowUnverifiedFocus"), true},
            {QStringLiteral("screenContext"), true},
            {QStringLiteral("clipboardHistory"), true},
            {QStringLiteral("retainFailedTakeAudio"), false},
            {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
        };
        response = KiviControl::requestSync(QStringLiteral("settings_set"), {{QStringLiteral("settings"), settings}},
                                            &ok, 1500);
        QVERIFY(ok);
        state = response.value(QStringLiteral("result")).toObject();
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("languageHint")).toString(),
                 QStringLiteral("hi-IN"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("autoPaste")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendEnabled")).toBool(),
                 true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendTrigger")).toString(),
                 QStringLiteral("Send now"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendAutoStop")).toBool(),
                 false);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendPressEnter")).toBool(),
                 false);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("voiceSendAllowTerminals")).toBool(),
                 true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("voiceSendAllowUnverifiedFocus")).toBool(),
                 true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("screenContext")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("clipboardHistory")).toBool(),
                 true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("appearance")).toString(),
                 QStringLiteral("light"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("incognito")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("idleTimeoutSecs")).toInt(), 300);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("pillVisibility")).toString(),
                 QStringLiteral("auto"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("pillPosition")).toString(),
                 QStringLiteral("top"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("sounds")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("audioWhenDictating")).toString(),
                 QStringLiteral("keepPlaying"));
        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendEnabled"), true},
                          {QStringLiteral("voiceSendTrigger"), QStringLiteral("!!!")}}}},
            &ok, 1500);
        QVERIFY(ok);
        state = response.value(QStringLiteral("result")).toObject();
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendTrigger")).toString(),
                 QStringLiteral("Send now"));
        QCOMPARE(state.value(QStringLiteral("settings")).toObject().value(QStringLiteral("voiceSendEnabled")).toBool(),
                 true);
        response = KiviControl::requestSync(QStringLiteral("google_cancel"), {}, &ok, 1500);
        QVERIFY(ok);
        response = KiviControl::requestSync(QStringLiteral("usage_get"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to view your plan and usage."));
        QVERIFY(!response.value(QStringLiteral("result")).toObject().value(QStringLiteral("oauthPending")).toBool());
        for (const QString &command : {QStringLiteral("clipboard_get"), QStringLiteral("clipboard_record"),
                                       QStringLiteral("clipboard_remove"), QStringLiteral("clipboard_clear"),
                                       QStringLiteral("clipboard_copy")}) {
            response = KiviControl::requestSync(
                command,
                {{QStringLiteral("text"), QStringLiteral("clip")},
                 {QStringLiteral("source"), QStringLiteral("general")}},
                &ok, 1500);
            QVERIFY(!ok);
            QCOMPARE(response.value(QStringLiteral("error")).toString(),
                     QStringLiteral("Sign in to manage clipboard history."));
        }
        response = KiviControl::requestSync(QStringLiteral("shortcuts_list"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to manage spoken shortcuts."));
        response = KiviControl::requestSync(QStringLiteral("edit_start"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in with your Sarvam account first."));
        response = KiviControl::requestSync(QStringLiteral("memory_get"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to manage memory."));
        response = KiviControl::requestSync(QStringLiteral("privacy_get"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to manage privacy and data."));
        response = KiviControl::requestSync(QStringLiteral("styles_get"), {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to manage styles."));
        response = KiviControl::requestSync(QStringLiteral("styles_save_rules"),
                                            {{QStringLiteral("rules"), QJsonArray{}}}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in to manage styles."));
        for (const QString &command : {QStringLiteral("styles_set_app_tone"), QStringLiteral("styles_reset_app"),
                                       QStringLiteral("styles_undo_app_reset"),
                                       QStringLiteral("styles_apply_app_to_style")}) {
            response = KiviControl::requestSync(
                command,
                {{QStringLiteral("bundleId"), QStringLiteral("app")},
                 {QStringLiteral("personaSlug"), QStringLiteral("global")},
                 {QStringLiteral("card"), QStringLiteral("formal")}},
                &ok, 1500);
            QVERIFY(!ok);
            QCOMPARE(response.value(QStringLiteral("error")).toString(),
                     QStringLiteral("Sign in to manage styles."));
        }
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path() + "/theme");
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend.languageHint(), QStringLiteral("hi-IN"), 2000);
        QCOMPARE(backend.autoPaste(), false);
        QVERIFY(backend.voiceSendEnabled());
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        QVERIFY(!backend.voiceSendAutoStop());
        QVERIFY(!backend.voiceSendPressEnter());
        QVERIFY(backend.voiceSendAllowTerminals());
        QVERIFY(backend.voiceSendAllowUnverifiedFocus());
        QVERIFY(backend.screenContext());
        QVERIFY(backend.clipboardHistory());
        QVERIFY(!backend.retainFailedTakeAudio());
        QCOMPARE(backend.appearance(), QStringLiteral("light"));
        QVERIFY(backend.incognito());
        QCOMPARE(backend.idleTimeoutSecs(), 300);
        QCOMPARE(backend.pillVisibility(), QStringLiteral("auto"));
        QCOMPARE(backend.pillPosition(), QStringLiteral("top"));
        QVERIFY(qFuzzyCompare(backend.pillScale(), 1.5));
        QCOMPARE(backend.sounds(), false);
        QCOMPARE(backend.audioWhenDictating(), QStringLiteral("keepPlaying"));
        QVERIFY(!backend.signedIn());
        QCOMPARE(backend.planUsage().value(QStringLiteral("loaded")).toBool(), false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *title = item(window->contentItem(), QStringLiteral("signInTitle"));
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QStringLiteral("Sign in to Kivi"));
        auto *google = item(window->contentItem(), QStringLiteral("googleSignInButton"));
        QVERIFY(google);
        QCOMPARE(google->property("text").toString(), QStringLiteral("Continue with Google"));
        QVERIFY(item(window->contentItem(), QStringLiteral("emailField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("screenContextSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendTriggerField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendAutoStopSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendPressEnterSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendAllowTerminalsSwitch")));
        QVERIFY(item(window->contentItem(),
                     QStringLiteral("voiceSendAllowUnverifiedFocusSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardHistorySwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("retainFailedTakeAudioSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("microphoneBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("appearanceBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("incognitoSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("idleTimeoutSpin")));
        QVERIFY(item(window->contentItem(), QStringLiteral("historySearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("incognitoChip")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillVisibilityBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillPositionBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillSizeSlider")));
        QVERIFY(item(window->contentItem(), QStringLiteral("soundsSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("audioWhenDictatingBox")));
        auto *voiceTriggerField = item(window->contentItem(), QStringLiteral("voiceSendTriggerField"));
        QVERIFY(voiceTriggerField);
        QCOMPARE(voiceTriggerField->property("text").toString(), QStringLiteral("Send now"));
        QAccessibleInterface *triggerInterface = QAccessible::queryAccessibleInterface(voiceTriggerField);
        QVERIFY(triggerInterface);
        QCOMPARE(triggerInterface->text(QAccessible::Name), QStringLiteral("Trigger word"));
        auto *emailField = item(window->contentItem(), QStringLiteral("emailField"));
        QVERIFY(emailField);
        emailField->forceActiveFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        QTest::keyClick(window, 'x');
        QTRY_COMPARE_WITH_TIMEOUT(emailField->property("text").toString(), QStringLiteral("x"), 1000);
        window->setProperty("page", 2);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(!emailField->hasActiveFocus());
        QTest::keyClick(window, '1');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 0, 1000);
        QCOMPARE(emailField->property("text").toString(), QStringLiteral("x"));
        window->setProperty("page", 1);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 1, 1000);
        auto *historySearchField = item(window->contentItem(), QStringLiteral("historySearchField"));
        QVERIFY(historySearchField);
        historySearchField->forceActiveFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        QTest::keyClick(window, '3');
        QTRY_COMPARE_WITH_TIMEOUT(historySearchField->property("text").toString(), QStringLiteral("3"), 1000);
        QCOMPARE(window->property("page").toInt(), 1);
        window->setProperty("page", 3);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 3, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(!historySearchField->hasActiveFocus());
        QTest::keyClick(window, '2');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 1, 1000);
        QCOMPARE(historySearchField->property("text").toString(), QStringLiteral("3"));
        window->setProperty("page", 2);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
        voiceTriggerField->forceActiveFocus();
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        const int pageBefore = window->property("page").toInt();
        QTest::keyClick(window, '2');
        QCOMPARE(window->property("page").toInt(), pageBefore);
        voiceTriggerField->setProperty("text", QStringLiteral("!!!"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(voiceTriggerField->property("text").toString(),
                                  QStringLiteral("Send now"), 1000);
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        backend.setVoiceSendTrigger(QStringLiteral("!!!"));
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        window->setProperty("page", 0);
        voiceTriggerField->setFocus(false);
        window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(item(window->contentItem(), QStringLiteral("planSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("planRefreshButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("planUsageBar")));
        QVERIFY(item(window->contentItem(), QStringLiteral("accountSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("sidebarUsage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navShortcuts")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutsPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutTriggerField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutReplacementField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutDescriptionField")));
        QTest::keyClick(window, '4');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 3, 1000);
        QVERIFY(item(window->contentItem(), QStringLiteral("navDictionary")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navMemory")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("memoryPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryWordField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryNoteField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryCategoryBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryAliasField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacySection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyZdrBanner")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyLocalWarningRow")));
        QVERIFY(item(window->contentItem(), QStringLiteral("deviceOnlySwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("scheduleDeletionButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("cancelDeletionButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("orgTrainingSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("orgZdrSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyPolicyButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navStyles")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesPersonasRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesAppsRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("romanizeSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleAppSearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRuleScopeBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRulesRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRuleField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("addStyleRuleButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleInheritedRulesSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleInheritedRulesRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navClipboard")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardSearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterAll")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterKivi")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterGeneral")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardRowsRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardClearButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardDisabledState")));
        QTest::keyClick(window, '5');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 4, 1000);
        QTest::keyClick(window, '6');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 5, 1000);
        QTest::keyClick(window, '7');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 6, 1000);
        QTest::keyClick(window, '8');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 7, 1000);

        QQmlComponent pillComponent(&engine, QUrl(QStringLiteral("qrc:/Pill.qml")));
        QScopedPointer<QObject> pillObject(pillComponent.create(engine.rootContext()));
        QVERIFY2(pillObject, qPrintable(pillComponent.errorString()));

        auto *help = window->findChild<QObject *>(QStringLiteral("help"));
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        // Move focus off any text field so its cursor-blink timer is not left
        // pending when the engine is torn down, then let the change settle.
        window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
        QTest::qWait(100);
        QCoreApplication::removeTranslator(&translator);
    }

    void voiceSendDaemonPolicy() {
        QTemporaryDir dir;
        const QString configDir = dir.path() + "/config";
        const QString dataDir = dir.path() + "/data";
        const QString runDir = dir.path() + "/run";
        const QString bin = dir.path() + "/bin";
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(configDir));
        QVERIFY(QDir().mkpath(dataDir));
        QVERIFY(QDir().mkpath(runDir));
        const QString hyprFile = dir.path() + "/activewindow.json";
        const QString clipboardFile = dir.path() + "/clipboard";
        const QString wtypeLog = dir.path() + "/wtype.log";
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));
        QVERIFY(write(clipboardFile, "previous"));
        QVERIFY(writeExecutable(bin + "/hyprctl", "#!/bin/bash\ncat '" + hyprFile.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(bin + "/wl-paste", fakeWlPaste(clipboardFile)));
        QVERIFY(writeExecutable(bin + "/wl-copy",
                                "#!/bin/bash\ncat > '" + clipboardFile.toUtf8() + "'\nexit 0\n"));
        QVERIFY(writeExecutable(bin + "/wtype",
                                "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + wtypeLog.toUtf8()
                                    + "'\nexit 0\n"));
        const QString expires = QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODateWithMs);
        QVERIFY(write(dataDir + "/session.json",
                      QJsonDocument(QJsonObject{
                                        {QStringLiteral("sessionToken"), QStringLiteral("session-token")},
                                        {QStringLiteral("orgJwt"), QStringLiteral("org-jwt")},
                                        {QStringLiteral("orgJwtExpires"), expires},
                                        {QStringLiteral("email"), QStringLiteral("demo@example.com")},
                                        {QStringLiteral("name"), QStringLiteral("Demo User")},
                                        {QStringLiteral("userId"), QStringLiteral("user-1")},
                                        {QStringLiteral("orgId"), QStringLiteral("org-1")},
                                        {QStringLiteral("workspaceId"), QStringLiteral("workspace-1")},
                                    })
                          .toJson(QJsonDocument::Compact)));

        ScopedEnv configEnv("KIVI_CONFIG_DIR", configDir.toUtf8());
        ScopedEnv dataEnv("KIVI_DATA_DIR", dataDir.toUtf8());
        ScopedEnv runtimeEnv("KIVI_RUNTIME_DIR", runDir.toUtf8());
        ScopedEnv socketEnv("KIVI_SOCKET_PATH", (runDir + "/control.sock").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");
        ScopedEnv pathEnv("PATH", (bin + ":" + qEnvironmentVariable("PATH")).toUtf8());
        MockAtspiBus atspi;
        QString atspiError;
        QVERIFY2(atspi.start(&atspiError), qPrintable(atspiError));
        ScopedEnv atspiEnv("AT_SPI_BUS_ADDRESS", atspi.address().toUtf8());

        FakeAudioCapture capture;
        QWebSocketServer server(QStringLiteral("kivi-voice-send"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const QString wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        QWebSocket *client = nullptr;
        bool sawContext = false;
        bool holdFinal = false;
        QString finalFormatted = QStringLiteral("Hello, hello, hello, send.");
        QString finalRaw = QStringLiteral("hello, hello, hello, send");
        QObject::connect(&server, &QWebSocketServer::newConnection, &server, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            client = ws;
            QObject::connect(ws, &QWebSocket::disconnected, ws, [&, ws] {
                if (client == ws)
                    client = nullptr;
            });
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-voice-send\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            QObject::connect(ws, &QWebSocket::textMessageReceived, ws, [&, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    sawContext = true;
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-voice-send\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    if (holdFinal)
                        return;
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("final")},
                        {QStringLiteral("formatted_text"), finalFormatted},
                        {QStringLiteral("raw_transcript"), finalRaw},
                        {QStringLiteral("resolved_persona"), QStringLiteral("personal")},
                        {QStringLiteral("resolved_preset"), QStringLiteral("casual")},
                    }).toJson(QJsonDocument::Compact)));
                }
            });
        });

        KiviDaemon daemon;
        daemon.setApiBaseUrlForTests(QUrl(QStringLiteral("http://127.0.0.1:1/")));
        daemon.setDictationSessionFactory([&](const DictationConfig &config, QObject *parent) {
            DictationConfig copy = config;
            copy.wsUrl = wsUrl;
            return new DictationSession(copy, &capture, parent);
        });
        QVERIFY(daemon.listen());

        bool ok = false;
        QJsonObject response = KiviControl::requestSync(QStringLiteral("status"), {}, &ok, 1500);
        QVERIFY(ok);
        QVERIFY(response.value(QStringLiteral("result")).toObject().value(QStringLiteral("signedIn")).toBool());
        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("autoPaste"), true},
                          {QStringLiteral("voiceSendEnabled"), true},
                          {QStringLiteral("voiceSendTrigger"), QStringLiteral("send")},
                          {QStringLiteral("voiceSendAutoStop"), true},
                          {QStringLiteral("voiceSendPressEnter"), true},
                          {QStringLiteral("voiceSendAllowTerminals"), false}}}},
            &ok, 1500);
        QVERIFY(ok);
        auto currentState = [&] {
            bool requestOk = false;
            const QJsonObject request =
                KiviControl::requestSync(QStringLiteral("status"), {}, &requestOk, 1500);
            return request.value(QStringLiteral("result")).toObject();
        };
        auto readText = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        auto wtypeLines = [&] { return readText(wtypeLog).split('\n', Qt::SkipEmptyParts); };

        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"hello, hello, hello, send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 2, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Hello, hello, hello"), 4000);
        QCOMPARE(currentState().value(QStringLiteral("phase")).toString(), QStringLiteral("idle"));
        QVERIFY(currentState().value(QStringLiteral("outputWarning")).toString().isEmpty());
        QCOMPARE(wtypeLines().size(), 2);
        QVERIFY(wtypeLines().at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines().at(1), returnKeyArgs());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        response = KiviControl::requestSync(QStringLiteral("history_list"), {}, &ok, 1500);
        QVERIFY(ok);
        const QJsonArray firstHistory = response.value(QStringLiteral("result")).toObject()
                                            .value(QStringLiteral("items")).toArray();
        QVERIFY(!firstHistory.isEmpty());
        QCOMPARE(firstHistory.first().toObject().value(QStringLiteral("formatted_text")).toString(),
                 QStringLiteral("Hello, hello, hello"));

        finalFormatted = QStringLiteral("Hello there");
        finalRaw = QStringLiteral("hello there");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"hello send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 1, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Hello there"), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("idle"), 4000);
        QCOMPARE(wtypeLines().size(), 1);
        QVERIFY(wtypeLines().first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines().first().contains(QStringLiteral("Return")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QVERIFY(currentState().value(QStringLiteral("outputWarning")).toString().contains(
            QStringLiteral("did not end with it")));

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendAutoStop"), false}}}},
            &ok, 1500);
        QVERIFY(ok);
        finalFormatted = QStringLiteral("Done, send");
        finalRaw = QStringLiteral("done send");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"hello send\"}"));
        QTest::qWait(150);
        QCOMPARE(currentState().value(QStringLiteral("phase")).toString(), QStringLiteral("listening"));
        QVERIFY(wtypeLines().isEmpty());
        response = KiviControl::requestSync(QStringLiteral("stop"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 2, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Done"), 4000);
        QCOMPARE(wtypeLines().size(), 2);
        QCOMPARE(wtypeLines().at(1), returnKeyArgs());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendAutoStop"), true}}}},
            &ok, 1500);
        QVERIFY(ok);
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"kitty","title":"shell","pid":4242})"));
        finalFormatted = QStringLiteral("Term, send");
        finalRaw = QStringLiteral("term send");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"term send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 1, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Term"), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("idle"), 4000);
        QCOMPARE(wtypeLines().size(), 1);
        QVERIFY(wtypeLines().first().contains(QStringLiteral("-M shift")));
        QVERIFY(!wtypeLines().first().contains(QStringLiteral("Return")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QVERIFY(currentState().value(QStringLiteral("outputWarning")).toString().contains(
            QStringLiteral("terminal")));

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendAllowTerminals"), true}}}},
            &ok, 1500);
        QVERIFY(ok);
        finalFormatted = QStringLiteral("Term2, send");
        finalRaw = QStringLiteral("term2 send");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"term2 send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 2, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Term2"), 4000);
        QCOMPARE(wtypeLines().size(), 2);
        QCOMPARE(wtypeLines().at(1), returnKeyArgs());
        QVERIFY(currentState().value(QStringLiteral("outputWarning")).toString().isEmpty());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendAllowTerminals"), false}}}},
            &ok, 1500);
        QVERIFY(ok);
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));

        atspi.mock.setFocused(false);
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        finalFormatted = QStringLiteral("Unknown, send");
        finalRaw = QStringLiteral("unknown send");
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"unknown send\"}"));
        QTest::qWait(150);
        QCOMPARE(currentState().value(QStringLiteral("phase")).toString(), QStringLiteral("listening"));
        QVERIFY(wtypeLines().isEmpty());
        response = KiviControl::requestSync(QStringLiteral("stop"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 1, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Unknown, send"), 4000);
        QCOMPARE(wtypeLines().size(), 1);
        QVERIFY(wtypeLines().first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines().first().contains(QStringLiteral("Return")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendAllowUnverifiedFocus"), true}}}},
            &ok, 1500);
        QVERIFY(ok);
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        finalFormatted = QStringLiteral("Unknown2, send");
        finalRaw = QStringLiteral("unknown2 send");
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"unknown2 send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 2, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("lastText")).toString(),
                                  QStringLiteral("Unknown2"), 4000);
        QCOMPARE(wtypeLines().size(), 2);
        QVERIFY(wtypeLines().at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines().at(1), returnKeyArgs());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        atspi.mock.setFocused(true);

        response = KiviControl::requestSync(QStringLiteral("history_list"), {}, &ok, 1500);
        QVERIFY(ok);
        const int historyBeforeTriggerOnly = response.value(QStringLiteral("result")).toObject()
                                                    .value(QStringLiteral("items")).toArray().size();
        finalFormatted = QStringLiteral("send");
        finalRaw = QStringLiteral("send");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"hello send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(wtypeLines().size() >= 1, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("idle"), 4000);
        QCOMPARE(wtypeLines().size(), 1);
        QCOMPARE(wtypeLines().first(), returnKeyArgs());
        QCOMPARE(currentState().value(QStringLiteral("lastText")).toString(), QString());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        response = KiviControl::requestSync(QStringLiteral("history_list"), {}, &ok, 1500);
        QVERIFY(ok);
        QCOMPARE(response.value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("items")).toArray().size(),
                 historyBeforeTriggerOnly);

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendPressEnter"), false}}}},
            &ok, 1500);
        QVERIFY(ok);
        finalFormatted = QStringLiteral("send");
        finalRaw = QStringLiteral("send");
        QFile::remove(wtypeLog);
        sawContext = false;
        QVERIFY(write(clipboardFile, "previous"));
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"hello send\"}"));
        QTRY_VERIFY_WITH_TIMEOUT(!currentState().value(QStringLiteral("outputWarning")).toString().isEmpty(),
                                 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("idle"), 4000);
        QVERIFY(wtypeLines().isEmpty());
        QCOMPARE(currentState().value(QStringLiteral("lastText")).toString(), QString());
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        response = KiviControl::requestSync(QStringLiteral("history_list"), {}, &ok, 1500);
        QVERIFY(ok);
        QCOMPARE(response.value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("items")).toArray().size(),
                 historyBeforeTriggerOnly);

        response = KiviControl::requestSync(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"),
              QJsonObject{{QStringLiteral("voiceSendPressEnter"), true},
                          {QStringLiteral("voiceSendAutoStop"), true}}}},
            &ok, 1500);
        QVERIFY(ok);
        holdFinal = true;
        finalFormatted = QStringLiteral("Held, send");
        finalRaw = QStringLiteral("held send");
        QFile::remove(wtypeLog);
        sawContext = false;
        response = KiviControl::requestSync(QStringLiteral("start"), {}, &ok, 1500);
        QVERIFY(ok);
        QTRY_VERIFY_WITH_TIMEOUT(client && sawContext, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("listening"), 4000);
        client->sendTextMessage(QStringLiteral("{\"type\":\"interim\",\"text\":\"held send\"}"));
        QTRY_COMPARE_WITH_TIMEOUT(currentState().value(QStringLiteral("phase")).toString(),
                                  QStringLiteral("finishing"), 4000);
        response = KiviControl::requestSync(QStringLiteral("cancel"), {}, &ok, 1500);
        QVERIFY(ok);
        QTest::qWait(150);
        QVERIFY(wtypeLines().isEmpty());
        QCOMPARE(currentState().value(QStringLiteral("phase")).toString(), QStringLiteral("idle"));
    }

    void signOutClearsLastDictation() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Private words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        QVERIFY(app.call("sign_out"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/identity/self-service/logout/api", "DELETE"), 1, 4000);
        const QJsonObject state = app.state();
        QVERIFY(!state.value("signedIn").toBool());
        QCOMPARE(state.value("lastText").toString(), QString());
        QCOMPARE(state.value("lastRaw").toString(), QString());
    }

    void completedDeletionClearsLastDictation() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Deleted words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-1"},
                          {"user_id", "user-1"},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.history().isEmpty());
        const QJsonObject state = app.state();
        QCOMPARE(state.value("lastText").toString(), QString());
        QCOMPARE(state.value("lastRaw").toString(), QString());
    }

    void workspaceDeletionStaysDeletedAfterRestart() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QString workspace = QStringLiteral("22222222-2222-2222-2222-222222222222");
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", org, workspace));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Workspace secret", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        QCOMPARE(app.history().size(), 1);
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-2"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", workspace},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.history().isEmpty());
        QVERIFY(app.restart());
        QVERIFY2(app.history().isEmpty(), "a restart rebuilt the deleted take from its retained recording");
    }

    void workspaceDeletionKeepsOtherTakes() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QString workspace = QStringLiteral("22222222-2222-2222-2222-222222222222");
        const QString elsewhere = QStringLiteral("33333333-3333-3333-3333-333333333333");
        DaemonHarness app;
        const QString data = app.dir.path() + "/data";
        QVERIFY(writeDemoSession(data, org, workspace));
        const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(-3600);
        struct Take {
            QString id, owner, org, workspace;
            int secondsFromCutoff;
            bool covered;
        };
        const QList<Take> takes{{"covered", "user-1", org, workspace, -60, true},
                                {"after-cutoff", "user-1", org, workspace, 60, false},
                                {"other-workspace", "user-1", org, elsewhere, -60, false},
                                {"other-org", "user-1", elsewhere, workspace, -60, false},
                                {"other-user", "user-2", org, workspace, -60, false}};
        {
            HistoryStore history(data + "/history.sqlite");
            Kivi::RetainedAudioStore audio(data + "/retained-audio");
            for (const Take &take : takes) {
                TakeRecord record;
                record.id = take.id;
                record.ownerId = take.owner;
                record.orgId = take.org;
                record.workspaceId = take.workspace;
                record.createdAt = cutoff.addSecs(take.secondsFromCutoff);
                record.status = QStringLiteral("failed");
                QVERIFY(history.add(record));
                QVERIFY(audio.save(take.id, take.owner, QByteArray(Kivi::kFrameBytes, 'a'), Kivi::kSampleRate, 1,
                                   {{"createdAt", record.createdAt.toString(Qt::ISODateWithMs)},
                                    {"status", "failed"},
                                    {"orgId", take.org},
                                    {"workspaceId", take.workspace}}));
            }
        }
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-3"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", workspace},
                          {"completed_at", cutoff.toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.restart());

        Kivi::RetainedAudioStore audio(data + "/retained-audio");
        HistoryStore history(data + "/history.sqlite");
        for (const Take &take : takes) {
            bool listed = false;
            for (const QVariant &row : history.listForOwner(take.owner))
                listed = listed || row.toMap().value("id").toString() == take.id;
            QVERIFY2(listed != take.covered, qPrintable("history: " + take.id));
            QVERIFY2(audio.contains(take.id) != take.covered, qPrintable("recording: " + take.id));
        }
    }

    void completedDeletionDropsRetryInFlight_data() {
        QTest::addColumn<bool>("fromRecording");
        QTest::newRow("from text") << false;
        QTest::newRow("from recording") << true;
    }

    void completedDeletionDropsRetryInFlight() {
        QFETCH(bool, fromRecording);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            if (request.path != "/v1/format-preview")
                return FakeSarvam::Response();
            return FakeSarvam::Response{200, compactJson({{"formatted", "Deleted words"},
                                                          {"formatting_degraded", false},
                                                          {"output_suspect", false}}), 1500};
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Deleted words", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(fromRecording));
        QVERIFY(app.dictate());
        const QString takeId = app.state().value("lastTakeId").toString();
        app.service.finalFor = nullptr;
        app.service.sawContext = false;
        QVERIFY(app.call("take_retry", {{"id", takeId}}));
        if (fromRecording) {
            QTRY_VERIFY_WITH_TIMEOUT(app.service.sawContext, 4000);
            app.service.client->sendTextMessage(
                QStringLiteral(R"({"type":"interim","segment_idx":0,"text":"Deleted words"})"));
            QTRY_COMPARE_WITH_TIMEOUT(app.state().value("partial").toString(), QStringLiteral("Deleted words"), 4000);
        } else {
            QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        }
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-4"},
                          {"user_id", "user-1"},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(!app.state().value("retrying").toBool());
        QCOMPARE(app.state().value("phase").toString(), QStringLiteral("idle"));
        QCOMPARE(app.state().value("partial").toString(), QString());
        QTest::qWait(2000);
        QVERIFY2(app.history().isEmpty(), "the retry put the deleted take back in history");
        QCOMPARE(app.state().value("lastText").toString(), QString());
        QCOMPARE(app.state().value("lastTakeId").toString(), QString());
    }

    void deletedTakeStaysDeletedDuringRetry_data() {
        QTest::addColumn<bool>("fromRecording");
        QTest::addColumn<QString>("command");
        QTest::newRow("delete, retry from text") << false << "history_delete";
        QTest::newRow("delete, retry from recording") << true << "history_delete";
        QTest::newRow("clear, retry from text") << false << "history_clear";
        QTest::newRow("clear, retry from recording") << true << "history_clear";
    }

    void deletedTakeStaysDeletedDuringRetry() {
        QFETCH(bool, fromRecording);
        QFETCH(QString, command);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path != "/v1/format-preview")
                return FakeSarvam::Response();
            return FakeSarvam::Response{200, compactJson({{"formatted", "Delete me"},
                                                          {"formatting_degraded", false},
                                                          {"output_suspect", false}}), 1000};
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Delete me", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(fromRecording));
        QVERIFY(app.dictate());
        const QString takeId = app.state().value("lastTakeId").toString();
        const QString pasteLog = app.dir.path() + "/paste.log";
        QVERIFY(writeExecutable(app.dir.path() + "/bin/wtype",
                                "#!/bin/bash\necho >> '" + pasteLog.toUtf8() + "'\n"));
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"autoPaste", true}}}}));
        app.service.finalFor = nullptr;
        app.service.sawContext = false;
        QVERIFY(app.call("take_retry", {{"id", takeId}}));
        if (fromRecording)
            QTRY_VERIFY_WITH_TIMEOUT(app.service.client && app.service.sawContext, 4000);
        else
            QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        QVERIFY(app.call(command, {{"id", takeId}}));
        QVERIFY(app.history().isEmpty());
        const QJsonObject afterDelete = app.state();
        if (fromRecording && app.service.client)
            app.service.client->sendTextMessage(QString::fromUtf8(compactJson(finalMessage("Delete me"))));
        QTest::qWait(1500);
        QVERIFY2(app.history().isEmpty(), "the finished retry put the deleted take back in history");
        QCOMPARE(lines(pasteLog), 0);
        QVERIFY(!afterDelete.value("retrying").toBool());
        QCOMPARE(afterDelete.value("phase").toString(), QStringLiteral("idle"));
    }

    void deletingDuringRetryAllMovesOn_data() {
        QTest::addColumn<bool>("deleteRunning");
        QTest::newRow("the running take") << true;
        QTest::newRow("a waiting take") << false;
    }

    void deletingDuringRetryAllMovesOn() {
        QFETCH(bool, deleteRunning);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path != "/v1/format-preview")
                return FakeSarvam::Response();
            return FakeSarvam::Response{200, compactJson({{"formatted", "Polished"},
                                                          {"formatting_degraded", false},
                                                          {"output_suspect", false}}), 1000};
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Older take", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        const QString older = app.state().value("lastTakeId").toString();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Newer take", true); };
        QVERIFY(app.dictate());
        const QString newer = app.state().value("lastTakeId").toString();
        QVERIFY(app.call("take_retry_all"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        QVERIFY(app.call("history_delete", {{"id", deleteRunning ? newer : older}}));
        const int requests = deleteRunning ? 2 : 1;
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), requests, 4000);
        QTRY_VERIFY_WITH_TIMEOUT(!app.state().value("retrying").toBool(), 4000);
        QCOMPARE(app.history().size(), 1);
        QCOMPARE(app.history().at(0).toObject().value("id").toString(), deleteRunning ? older : newer);
        QCOMPARE(app.history().at(0).toObject().value("status").toString(), QStringLiteral("complete"));
        QCOMPARE(app.state().value("error").toString(), QString());
    }

    void deletedRetryLeavesTheNextSignInAlone() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", 0));
        bool holdTokens = false;
        int held = 0;
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path != "/api/v2/auth/jwt")
                return FakeSarvam::Response();
            if (holdTokens && ++held == 1)
                return FakeSarvam::Response{500, "{}", 500};
            const QString expired = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            return FakeSarvam::Response{200, compactJson({{"token", "org-jwt"}, {"expires_at", expired}}),
                                        holdTokens ? 1500 : 0};
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Older take", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        const QString older = app.state().value("lastTakeId").toString();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Newer take", true); };
        QVERIFY(app.dictate());
        const QString newer = app.state().value("lastTakeId").toString();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Polished"); };
        QTest::qWait(300);
        holdTokens = true;
        QVERIFY(app.call("take_retry_all"));
        QTRY_COMPARE_WITH_TIMEOUT(held, 1, 4000);
        QVERIFY(app.call("history_delete", {{"id", newer}}));
        QTRY_COMPARE_WITH_TIMEOUT(app.history().at(0).toObject().value("status").toString(),
                                  QStringLiteral("complete"), 4000);
        QCOMPARE(app.history().size(), 1);
        QCOMPARE(app.history().at(0).toObject().value("id").toString(), older);
        QCOMPARE(app.state().value("error").toString(), QString());
    }

    void retryUsesResolvedStylePreset_data() {
        QTest::addColumn<bool>("fromRecording");
        QTest::addColumn<QString>("resolved");
        QTest::addColumn<QString>("settingAtTake");
        QTest::addColumn<QString>("settingAtRetry");
        QTest::addColumn<QString>("expected");
        for (const bool recording : {false, true}) {
            const QByteArray from = recording ? "from recording, " : "from text, ";
            QTest::newRow(from + "resolved by server")
                << recording << "formal" << "casual" << "casual" << "formal";
            QTest::newRow(from + "none sent") << recording << "" << "formal" << "formal" << "formal";
            QTest::newRow(from + "none sent, setting chosen later")
                << recording << "" << "" << "formal" << "formal";
        }
    }

    void retryUsesResolvedStylePreset() {
        QFETCH(bool, fromRecording);
        QFETCH(QString, resolved);
        QFETCH(QString, settingAtTake);
        QFETCH(QString, settingAtRetry);
        QFETCH(QString, expected);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray previewBody;
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path != "/v1/format-preview")
                return FakeSarvam::Response();
            previewBody = request.body;
            return FakeSarvam::Response{200, compactJson({{"formatted", "Hello world"},
                                                          {"formatting_degraded", false},
                                                          {"output_suspect", false}})};
        };
        app.service.finalFor = [&](const QJsonObject &) {
            QJsonObject message = finalMessage("Hello world", true);
            message.insert("resolved_preset", resolved);
            return message;
        };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(fromRecording));
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"stylePreset", settingAtTake}}}}));
        QVERIFY(app.dictate());
        const QString takeId = app.state().value("lastTakeId").toString();
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"stylePreset", settingAtRetry}}}}));
        QString replayPreset;
        app.service.finalFor = [&](const QJsonObject &endOfSpeech) {
            replayPreset = endOfSpeech.value("general_app_style_preset").toString();
            QJsonObject message = finalMessage("Hello world");
            message.remove("resolved_preset");
            return message;
        };
        QVERIFY(app.call("take_retry", {{"id", takeId}}));
        if (fromRecording) {
            QTRY_COMPARE_WITH_TIMEOUT(replayPreset, expected, 4000);
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(!previewBody.isEmpty(), 4000);
            QCOMPARE(QJsonDocument::fromJson(previewBody).object().value("base_preset").toString(), expected);
        }
        QTRY_COMPARE_WITH_TIMEOUT(app.history().at(0).toObject().value("status").toString(),
                                  QStringLiteral("complete"), 4000);
        QCOMPARE(app.history().at(0).toObject().value("style_preset").toString(), expected);
    }

    void completedDeletionKeepsNewerDictation_data() {
        QTest::addColumn<bool>("incognito");
        QTest::newRow("saved") << false;
        QTest::newRow("incognito") << true;
    }

    void completedDeletionKeepsNewerDictation() {
        QFETCH(bool, incognito);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Newer words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"incognito", incognito}}}}));
        QVERIFY(app.dictate());
        const QString takeId = app.state().value("lastTakeId").toString();
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-7"},
                          {"user_id", "user-1"},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(-60).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(app.state().value("lastText").toString(), QStringLiteral("Newer words"));
        QCOMPARE(app.state().value("lastTakeId").toString(), takeId);
    }

    void completedDeletionKeepsDictationInProgress() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Earlier words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Later words"); };
        app.service.sawContext = false;
        QVERIFY(app.call("start"));
        QTRY_VERIFY_WITH_TIMEOUT(app.service.sawContext, 4000);
        app.capture.feed(QByteArray(Kivi::kFrameBytes, 'a'));
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-5"},
                          {"user_id", "user-1"},
                          {"completed_at", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(app.state().value("lastText").toString(), QString());
        QVERIFY(app.call("stop"));
        QTRY_COMPARE_WITH_TIMEOUT(app.state().value("lastText").toString(), QStringLiteral("Later words"), 4000);
        const QJsonArray history = app.history();
        QCOMPARE(history.size(), 1);
        QCOMPARE(history.first().toObject().value("id"), app.state().value("lastTakeId"));
    }

    void workspaceDeletionClearsOnlyItsLastDictation_data() {
        QTest::addColumn<QString>("deletedWorkspace");
        QTest::addColumn<QString>("remaining");
        QTest::newRow("this workspace") << "22222222-2222-2222-2222-222222222222" << "";
        QTest::newRow("another workspace") << "33333333-3333-3333-3333-333333333333" << "Kept words";
    }

    void workspaceDeletionClearsOnlyItsLastDictation() {
        QFETCH(QString, deletedWorkspace);
        QFETCH(QString, remaining);
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", org, "22222222-2222-2222-2222-222222222222"));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Kept words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-6"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", deletedWorkspace},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(app.state().value("lastText").toString(), remaining);
    }

    void signOutDropsInFlightAccountData() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, R"({"nodes":[]})", 800};
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{
                    200, R"({"shortcuts":[{"id":"s1","trigger":"my address","replacement":"12 Private Road"}]})", 800};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected() && backend.signedIn(), 2000);
        backend.refreshMemory();
        backend.refreshShortcuts();
        QTRY_VERIFY_WITH_TIMEOUT(app.sarvam.count("/v1/memory-forest") && app.sarvam.count("/v1/spoken-shortcuts"),
                                 4000);
        backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.signedIn(), 2000);
        QTest::qWait(1500);
        QStringList leaked;
        if (!backend.shortcuts().isEmpty())
            leaked << "shortcuts";
        if (backend.memoryLoaded())
            leaked << "memory";
        QVERIFY2(leaked.isEmpty(), qPrintable("the signed-out account's data came back: " + leaked.join(", ")));
    }

    void signOutDropsInFlightAccountChanges() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, R"({"nodes":[]})", 800};
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, "{}", 800};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected() && backend.signedIn(), 2000);
        backend.deleteDictionaryTerm("m1");
        backend.createShortcut("my address", "12 Private Road", "");
        backend.updateShortcut("s1", "my address", "12 Private Road", "");
        backend.deleteShortcut("s1");
        QTRY_VERIFY_WITH_TIMEOUT(app.sarvam.count("/v1/memory-forest") == 1
                                     && app.sarvam.count("/v1/spoken-shortcuts") == 3,
                                 4000);
        backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.signedIn(), 2000);
        QTest::qWait(1500);
        QVERIFY(!backend.memoryLoaded());
        QCOMPARE(backend.memoryError(), QString());
        QCOMPARE(backend.shortcutsError(), QString());
    }

    void signOutClearsAccountForms() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QVERIFY(app.start());
        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        QTRY_VERIFY_WITH_TIMEOUT(ui.backend.signedIn(), 2000);
        auto *shortcuts = item(ui.window->contentItem(), "shortcutsPage");
        auto *dictionary = item(ui.window->contentItem(), "dictionaryPage");
        QVERIFY(shortcuts && dictionary);
        QVERIFY(QMetaObject::invokeMethod(shortcuts, "beginEdit",
                                          Q_ARG(QVariant, QVariantMap({{"id", "s1"},
                                                                       {"trigger", "my address"},
                                                                       {"replacement", "12 Private Road"},
                                                                       {"description", "home"}}))));
        QVERIFY(QMetaObject::invokeMethod(dictionary, "beginEdit",
                                          Q_ARG(QVariant, QVariantMap({{"id", "m1"},
                                                                       {"canonicalWords", "Private Name"},
                                                                       {"description", "a friend"}}))));
        const QStringList fields{"shortcutTriggerField", "shortcutReplacementField", "shortcutDescriptionField",
                                 "dictionaryWordField", "dictionaryNoteField"};
        for (const QString &name : fields)
            QVERIFY2(!item(ui.window->contentItem(), name)->property("text").toString().isEmpty(), qPrintable(name));
        ui.backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!ui.backend.signedIn(), 2000);
        for (const QString &name : fields)
            QCOMPARE(item(ui.window->contentItem(), name)->property("text").toString(), QString());
        QCOMPARE(shortcuts->property("editingId").toString(), QString());
        QCOMPARE(dictionary->property("editingId").toString(), QString());
    }

    void dictationStartReportsRefusal() {
        DaemonHarness app;
        QVERIFY(app.start());
        for (const QString &command : {QStringLiteral("start"), QStringLiteral("toggle")}) {
            QJsonObject response;
            QVERIFY2(!app.call(command, {}, &response),
                     qPrintable(command + " reported success while signed out"));
            QCOMPARE(response.value("error").toString(), QStringLiteral("Sign in with your Sarvam account first."));
        }
    }

    void dictationStartReportsRefusalDuringEdit() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = slowJwtMint;
        QVERIFY(app.start());
        QVERIFY(writeFakeSelection(app.dir.path()));
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.call("edit_start"));
        for (const QString &command : {QStringLiteral("start"), QStringLiteral("toggle")}) {
            QJsonObject response;
            QVERIFY2(!app.call(command, {}, &response),
                     qPrintable(command + " reported success during an edit"));
            QCOMPARE(response.value("error").toString(), QStringLiteral("Finish the current edit first."));
            QCOMPARE(app.state().value("phase").toString(), QStringLiteral("connecting"));
        }
        QVERIFY2(app.call("edit_toggle"), "cancelling the edit reported an earlier refusal");
        QCOMPARE(app.state().value("phase").toString(), QStringLiteral("idle"));
    }

    void toggleStopsWhileConnecting_data() {
        QTest::addColumn<QString>("command");
        QTest::newRow("dictation") << QStringLiteral("toggle");
        QTest::newRow("edit") << QStringLiteral("edit_toggle");
    }

    void toggleStopsWhileConnecting() {
        QFETCH(QString, command);
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = slowJwtMint;
        QVERIFY(app.start());
        QVERIFY(writeFakeSelection(app.dir.path()));
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.call(command));
        QCOMPARE(app.state().value("phase").toString(), QStringLiteral("connecting"));
        QVERIFY(app.call(command));
        QTest::qWait(1800);
        QVERIFY2(!app.capture.started, "the second press started the microphone instead of stopping");
        QCOMPARE(app.state().value("phase").toString(), QStringLiteral("idle"));
    }

    void toggleDuringRetryStartsDictation() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = slowJwtMint;
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Try again", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        app.capture.started = false;
        QVERIFY(app.call("take_retry", {{"id", app.state().value("lastTakeId").toString()}}));
        QCOMPARE(app.state().value("phase").toString(), QStringLiteral("connecting"));
        QVERIFY(app.call("toggle"));
        QTRY_VERIFY_WITH_TIMEOUT(app.capture.started, 4000);
        QVERIFY(app.call("cancel"));
    }

    void editToggleKeepsPendingEditDuringRetry() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/edit")
                return FakeSarvam::Response{200, compactJson({{"text", "Edited words"}}), 400};
            return slowJwtMint(request);
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Try again", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        const QString takeId = app.state().value("lastTakeId").toString();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Make it shorter"); };
        QVERIFY(writeFakeSelection(app.dir.path()));
        app.service.sawContext = false;
        QVERIFY(app.call("edit_start"));
        QTRY_VERIFY_WITH_TIMEOUT(app.service.client && app.service.sawContext, 4000);
        app.capture.feed(QByteArray(Kivi::kFrameBytes, 'a'));
        QVERIFY(app.call("edit_stop"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/edit"), 1, 4000);
        QVERIFY(app.call("take_retry", {{"id", takeId}}));
        QVERIFY(app.call("edit_toggle"));
        QTRY_VERIFY_WITH_TIMEOUT(QJsonDocument(app.history()).toJson().contains("Edited words"), 4000);
        QVERIFY(app.call("start"));
        QVERIFY(app.call("cancel"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#BBD987"));
        QCOMPARE(theme.accentForeground(), QColor("#06070E"));
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        QCOMPARE(theme.foreground(), QColor("#E9E7DD"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#000000"));
        QCOMPARE(theme.colors().value("stateListening").value<QColor>(), QColor("#F8A86C"));
        QCOMPARE(theme.displayFont(), QStringLiteral("Space Grotesk SemiBold"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#3F6220"));
        QCOMPARE(theme.accentForeground(), QColor("#FFFFFF"));
        QCOMPARE(theme.background(), QColor("#F6F3EA"));
        QCOMPARE(theme.foreground(), QColor("#20241F"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#F0ECE1"));
        QCOMPARE(theme.colors().value("sideRowSelected").value<QColor>(), QColor("#E2DCCF"));
        QCOMPARE(theme.colors().value("accentText").value<QColor>(), QColor("#254922"));
        QCOMPARE(theme.colors().value("accentWash").value<QColor>(), QColor("#E3EFD2"));
        QCOMPARE(theme.colors().value("danger").value<QColor>(), QColor("#B23A22"));
        QVERIFY(theme.light());
        QVERIFY(contrastRatio(theme.colors().value("accentText").value<QColor>(),
                              theme.colors().value("accentWash").value<QColor>()) >= 4.5);

        const auto verifyPalette = [&](const QVariantMap &palette) {
            const auto color = [&](const char *key) { return palette.value(key).value<QColor>(); };
            QVERIFY(contrastRatio(color("foreground"), color("background")) >= 7.0);
            QVERIFY(contrastRatio(color("accent"), color("background")) >= 4.5);
            QVERIFY(contrastRatio(color("accentForeground"), color("accent")) >= 4.5);
            QVERIFY(contrastRatio(color("accentText"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("sideRowSelected")) >= 4.5);
            QVERIFY(contrastRatio(color("danger"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("sideText"), color("sideBackground")) >= 7.0);
            QVERIFY(contrastRatio(color("sideSecondary"), color("sideBackground")) >= 4.5);
            QVERIFY(contrastRatio(color("border1"), color("surface1")) >= 1.25);
        };
        verifyPalette(theme.colors());

        theme.setAppearance(QStringLiteral("dark"));
        QCOMPARE(theme.appearance(), QStringLiteral("dark"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        verifyPalette(theme.colors());
        theme.setAppearance(QStringLiteral("light"));
        QVERIFY(theme.light());
        theme.setAppearance(QStringLiteral("bogus"));
        QCOMPARE(theme.appearance(), QStringLiteral("system"));
        QVERIFY(theme.light());
    }

    void primaryButtonUsesThemeColors() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));

        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/PrimaryButton.qml")));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *button = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(button);
        auto *background = button->property("background").value<QQuickItem *>();
        auto *label = button->property("contentItem").value<QQuickItem *>();
        QVERIFY(background);
        QVERIFY(label);

        const auto verifyColors = [&] {
            const QColor fill = background->property("color").value<QColor>();
            const QColor text = label->property("color").value<QColor>();
            QCOMPARE(fill, theme.accent());
            QCOMPARE(text, theme.accentForeground());
            button->setProperty("enabled", false);
            const QColor disabledFill = background->property("color").value<QColor>();
            const QColor disabledText = label->property("color").value<QColor>();
            QCOMPARE(disabledFill, theme.colors().value("sideRowSelected").value<QColor>());
            QCOMPARE(disabledText, theme.colors().value("muted").value<QColor>());
            QVERIFY(contrastRatio(disabledFill, disabledText) >= 4.5);
        };

        verifyColors();
        theme.setAppearance(QStringLiteral("dark"));
        button->setProperty("enabled", true);
        verifyColors();
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void protocolSuspectFlagsAndReplayChunks() {
        QJsonObject finalObject{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatted_text"), QStringLiteral("ok")},
            {QStringLiteral("raw_transcript"), QStringLiteral("raw")},
            {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("raw_ladder_exhausted"), true},
                                                     {QStringLiteral("client_take_id"), QStringLiteral("take-1")}}},
            {QStringLiteral("raw_segments"), QJsonArray{QStringLiteral("raw"), QStringLiteral("parts")}},
        };
        const Kivi::ServerMessage degraded = Kivi::parseServerMessage(finalObject);
        QVERIFY(degraded.formattingDegraded);
        QVERIFY(degraded.outputSuspect);
        QVERIFY(!degraded.recoveryClean());
        QCOMPARE(degraded.clientTakeId, QStringLiteral("take-1"));
        QCOMPARE(degraded.rawSegments.join(QStringLiteral(" ")), QStringLiteral("raw parts"));

        const QJsonObject cleanObject{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatted_text"), QStringLiteral("ok")},
            {QStringLiteral("raw_transcript"), QStringLiteral("raw")},
            {QStringLiteral("formatting_degraded"), false},
            {QStringLiteral("output_suspect"), false},
        };
        const Kivi::ServerMessage clean = Kivi::parseServerMessage(cleanObject);
        QVERIFY(clean.recoveryClean());
        QVERIFY(!clean.outputSuspect);
        QVERIFY(!clean.formattingDegraded);

        const QJsonObject absent{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatted_text"), QStringLiteral("ok")},
            {QStringLiteral("raw_transcript"), QStringLiteral("raw")},
        };
        const Kivi::ServerMessage omitted = Kivi::parseServerMessage(absent);
        QVERIFY(!omitted.recoveryClean());
        QVERIFY(!omitted.outputSuspect);

        const QJsonObject slices{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatting_degraded_slices"), 2.0},
        };
        QVERIFY(Kivi::parseServerMessage(slices).formattingDegraded);
        const QJsonObject markup{
            {QStringLiteral("type"), QStringLiteral("final")},
            {QStringLiteral("formatting_meta"),
             QJsonObject{{QStringLiteral("output_suspect"), true}}},
        };
        QVERIFY(Kivi::parseServerMessage(markup).outputSuspect);

        Kivi::AddressedTake take(QUuid::createUuid());
        take.append(QByteArray(Kivi::kFrameBytes, 'a'));
        take.append(QByteArray(100, 'b'));
        take.finish();
        QCOMPARE(take.pcm().size(), 2 * Kivi::kFrameBytes);
        const QList<Kivi::AddressedTake::Chunk> replay = take.replayChunks(1);
        QCOMPARE(replay.size(), 1);
        QCOMPARE(replay.first().firstSequence, quint64(1));
        QCOMPARE(replay.first().pcm.size(), Kivi::kFrameBytes);
        QCOMPARE(replay.first().pcm.left(100), QByteArray(100, 'b'));
    }

    void secureStorageHistoryAndDeletionLedger() {
        QTemporaryDir dir;
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");

        const QByteArray key = Kivi::SecureStore::dataKey(QStringLiteral("selftest"));
        QCOMPARE(key.size(), 32);
        QCOMPARE(Kivi::SecureStore::dataKey(QStringLiteral("selftest")), key);
        const QByteArray encrypted = Kivi::SecureStore::encrypt(QByteArrayLiteral("hello secret"), key);
        QVERIFY(Kivi::SecureStore::isEncrypted(encrypted));
        QVERIFY(!encrypted.contains("hello secret"));
        QByteArray plain;
        QVERIFY(Kivi::SecureStore::decrypt(encrypted, key, &plain));
        QCOMPARE(plain, QByteArrayLiteral("hello secret"));
        QVERIFY(Kivi::SecureStore::decrypt(Kivi::SecureStore::encrypt(QByteArray(), key), key, &plain));
        QVERIFY(plain.isEmpty());
        QByteArray tampered = encrypted;
        tampered[tampered.size() / 2] = static_cast<char>(tampered.at(tampered.size() / 2) ^ 0x55);
        QVERIFY(!Kivi::SecureStore::decrypt(tampered, key, &plain));

        HistoryStore history(dir.path() + "/history.sqlite");
        QVERIFY(history.isValid());
        TakeRecord first;
        first.id = QStringLiteral("a-old");
        first.ownerId = QStringLiteral("user-a");
        first.orgId = QStringLiteral("org-1");
        first.workspaceId = QStringLiteral("ws-1");
        first.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:00:00.000Z"), Qt::ISODateWithMs);
        first.rawText = QStringLiteral("old");
        first.formattedText = QStringLiteral("old");
        TakeRecord second = first;
        second.id = QStringLiteral("a-new");
        second.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T11:00:00.000Z"), Qt::ISODateWithMs);
        second.workspaceId = QStringLiteral("ws-2");
        second.formattedText = QStringLiteral("new");
        TakeRecord other = first;
        other.id = QStringLiteral("b-old");
        other.ownerId = QStringLiteral("user-b");
        QVERIFY(history.add(first));
        QVERIFY(history.add(second));
        QVERIFY(history.add(other));
        history.setOwner(QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"));
        QCOMPARE(history.count(), 2);
        QCOMPARE(history.listForOwner(QStringLiteral("user-b")).size(), 1);
        QVERIFY(history.purgeOwnerBefore(QStringLiteral("user-a"),
                                         second.createdAt.addSecs(-1), QStringLiteral("org-1"),
                                         QStringLiteral("ws-1"), false));
        QCOMPARE(history.count(), 1);
        QCOMPARE(history.list().first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("a-new"));
        QVERIFY(history.clear());
        QCOMPARE(history.count(), 0);
        QCOMPARE(history.listForOwner(QStringLiteral("user-b")).size(), 1);
        TakeRecord legacy = first;
        legacy.id = QStringLiteral("legacy");
        legacy.ownerId.clear();
        history.setOwner(QString());
        QVERIFY(history.add(legacy));
        history.setOwner(QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"));
        QVERIFY(history.claimUnclaimed(QStringLiteral("user-a"), QStringLiteral("org-1"),
                                       QStringLiteral("ws-1")) >= 1);
        QCOMPARE(history.listForOwner(QStringLiteral("user-a")).size(), 1);
        QCOMPARE(history.listForOwner(QStringLiteral("user-a")).first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("legacy"));

        Kivi::RetainedAudioStore audio(dir.path() + "/retained");
        const QByteArray pcm(Kivi::kFrameBytes * 2, 'x');
        QVERIFY(audio.save(QStringLiteral("take-old"), QStringLiteral("user-a"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T10:00:00.000Z")}}));
        QVERIFY(audio.save(QStringLiteral("take-new"), QStringLiteral("user-a"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T11:00:00.000Z")}}));
        QVERIFY(audio.save(QStringLiteral("take-b"), QStringLiteral("user-b"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T10:00:00.000Z")}}));
        const QDateTime cutoff = QDateTime::fromString(QStringLiteral("2026-12-24T10:30:00.000Z"),
                                                       Qt::ISODateWithMs);
        QCOMPARE(audio.purgeBefore(QStringLiteral("user-a"), cutoff), 1);
        QVERIFY(!audio.contains(QStringLiteral("take-old")));
        QVERIFY(audio.contains(QStringLiteral("take-new")));
        QVERIFY(audio.contains(QStringLiteral("take-b")));
        const QFileDevice::Permissions perms =
            QFile::permissions(dir.path() + "/retained/take-new.wav");
        QVERIFY((perms & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0);
        QVERIFY(audio.clearOwner(QStringLiteral("user-a")));
        QVERIFY(!audio.contains(QStringLiteral("take-new")));
        QVERIFY(audio.contains(QStringLiteral("take-b")));

        DeletionLedger ledger(dir.path() + "/deletion.sqlite");
        QVERIFY(ledger.isValid());
        QDateTime parsed;
        QVERIFY(!DeletionLedger::parseUtcStrict(QStringLiteral("2026-12-24T10:00:00"), &parsed));
        QVERIFY(DeletionLedger::parseUtcStrict(QStringLiteral("2026-12-24T10:00:00.123Z"), &parsed));
        const QString org = QStringLiteral("01a01bd8-2cd7-7c19-be6e-59b037425827");
        const QString ws = QStringLiteral("01a01bd8-2cea-7b61-95e4-7a640cf85023");
        DeletionPurge accepted;
        QVERIFY(!ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("bad"), parsed,
                                       QStringLiteral("not-a-guid"), QString(), &accepted));
        QVERIFY(ledger.recordPreflight(QStringLiteral("u")));
        QVERIFY(ledger.read(QStringLiteral("u")).reconciliationRequired);
        QVERIFY(ledger.recordScheduled(QStringLiteral("u"), QStringLiteral("req"),
                                       parsed.addDays(7), org, ws));
        QVERIFY(!ledger.read(QStringLiteral("u")).reconciliationRequired);
        QVERIFY(ledger.recordCancelled(QStringLiteral("u")));
        QVERIFY(ledger.read(QStringLiteral("u")).pendingId.isEmpty());
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-1"), parsed, org, ws,
                                      &accepted));
        QCOMPARE(accepted.id, QStringLiteral("del-1"));
        QVERIFY(!accepted.accountWide);
        QVERIFY(ledger.read(QStringLiteral("u")).hasPurgeOwed());
        accepted = DeletionPurge();
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-1"), parsed, org, ws,
                                      &accepted));
        QVERIFY(accepted.id.isEmpty());
        accepted = DeletionPurge();
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-2"), parsed.addSecs(1),
                                      QString(), QString(), &accepted));
        QCOMPARE(accepted.id, QStringLiteral("del-2"));
        QVERIFY(accepted.accountWide);
        QCOMPARE(ledger.owedPurges().size(), 1);
        QVERIFY(ledger.markWipeOwed(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(ledger.wipeOwedOwners().contains(QStringLiteral("u")));
        QVERIFY(ledger.finishPurge(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(ledger.owedPurges().isEmpty());
        QVERIFY(ledger.clearWipeOwed(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(!ledger.wipeOwedOwners().contains(QStringLiteral("u")));
    }

    void clipboardEncryptionAndOwnerPurge() {
        QTemporaryDir dir;
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");
        const QString path = dir.path() + "/clipboard-history.json";
        Kivi::ClipboardHistory clipboard(path);
        clipboard.setOwner(QStringLiteral("user-a"));
        clipboard.recordText(QStringLiteral("secret alpha"), QStringLiteral("kivi"));
        QFile stored(path);
        QVERIFY(stored.open(QIODevice::ReadOnly));
        const QByteArray raw = stored.readAll();
        stored.close();
        QVERIFY(Kivi::SecureStore::isEncrypted(raw));
        QVERIFY(!raw.contains("secret alpha"));
        Kivi::ClipboardHistory reloaded(path);
        reloaded.setOwner(QStringLiteral("user-a"));
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.rows().first().toMap().value(QStringLiteral("text")).toString(),
                 QStringLiteral("secret alpha"));
        const QDateTime future = QDateTime::currentDateTimeUtc().addSecs(5);
        QVERIFY(reloaded.purgeOwnerBefore(QStringLiteral("someone-else"), future));
        QVERIFY(QFile::exists(path));
        QVERIFY(reloaded.purgeOwnerBefore(QStringLiteral("user-a"), future));
        QVERIFY(!QFile::exists(path));
        QCOMPARE(reloaded.count(), 0);
    }

    void pasteSafetyHelpers() {
        QCOMPARE(parseClipboardTypes(QByteArrayLiteral("text/plain\nimage/png\ntext/plain\n")).size(), 2);
        ActiveWindow passwordManager;
        passwordManager.className = QStringLiteral("org.keepassxc.KeePassXC");
        passwordManager.valid = true;
        QVERIFY(isSensitivePasteTarget(passwordManager));
        ActiveWindow terminal;
        terminal.className = QStringLiteral("kitty");
        terminal.title = QStringLiteral("shell");
        terminal.valid = true;
        QVERIFY(!isSensitivePasteTarget(terminal));
        ActiveWindow titleOnly;
        titleOnly.title = QStringLiteral("Enter your password");
        titleOnly.valid = true;
        QVERIFY(isSensitivePasteTarget(titleOnly));
        ActiveWindow expected;
        expected.className = QStringLiteral("firefox");
        expected.title = QStringLiteral("Compose");
        expected.pid = 4242;
        expected.valid = true;
        ActiveWindow current = expected;
        QVERIFY(pasteTargetsMatch(expected, current));
        current.pid = 4243;
        QVERIFY(!pasteTargetsMatch(expected, current));
        current = expected;
        current.className = QStringLiteral("chromium");
        QVERIFY(!pasteTargetsMatch(expected, current));

        ActiveWindow addressed = expected;
        addressed.address = QStringLiteral("0xabc");
        QVERIFY(pasteTargetsMatchStrict(addressed, addressed));
        QVERIFY(pasteTargetsMatchStable(addressed, addressed));
        QVERIFY(pasteTargetsMatch(addressed, addressed));
        current = addressed;
        current.address = QStringLiteral("0xdef");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(!pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.title = QStringLiteral("Other");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.title.clear();
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.pid = 4243;
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        current = addressed;
        current.className = QStringLiteral("chromium");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        current = addressed;
        current.address.clear();
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
    }

    void clipboardReadsKeepExactBytes() {
        QTemporaryDir dir;
        const QString clipboardFile = dir.path() + "/clipboard";
        const QString slowCopy = dir.path() + "/slow-copy";
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile)));
        QVERIFY(writeExecutable(dir.path() + "/wl-copy",
                                "#!/bin/bash\ncat > '" + clipboardFile.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(dir.path() + "/wtype",
                                "#!/bin/bash\n[ -f '" + slowCopy.toUtf8() + "' ] || exit 0\n"
                                "(sleep 0.2; printf copied > '" + clipboardFile.toUtf8() + "') >/dev/null 2>&1 &\n"));
        ScopedEnv pathEnv("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        auto clipboard = [&] {
            QFile file(clipboardFile);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };

        QVERIFY(write(clipboardFile, "previous"));
        QCOMPARE(captureClipboardSelection(ActiveWindow{}), QString());
        QCOMPARE(clipboard(), QByteArray("previous"));

        QVERIFY(write(slowCopy, ""));
        QCOMPARE(captureClipboardSelection(ActiveWindow{}, 2000), QStringLiteral("copied"));
        QCOMPARE(clipboard(), QByteArray("previous"));

        QVERIFY(write(clipboardFile, "line\n"));
        QVERIFY(restoreClipboardSnapshot(snapshotClipboard()));
        QCOMPARE(clipboard(), QByteArray("line\n"));

        const QByteArray image("\x89PNG\r\n\x1a\n\0\xff\n", 11);
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile, "image/png")));
        QVERIFY(write(clipboardFile, image));
        QVERIFY(restoreClipboardSnapshot(snapshotClipboard()));
        QCOMPARE(clipboard(), image);
    }

    void clipboardSelectionIgnoresUnchangedClipboard_data() {
        QTest::addColumn<QByteArray>("types");
        QTest::addColumn<int>("size");
        QByteArray sixteen = "text/html\n";
        for (int i = 0; i < 15; ++i)
            sixteen += "application/x-" + QByteArray::number(i) + "\n";
        QTest::newRow("plain text after the 16th type") << sixteen + "text/plain;charset=utf-8" << 6;
        QTest::newRow("plain text over 4 MB")
            << QByteArray("text/html\ntext/plain;charset=utf-8") << 5 * 1024 * 1024;
        QTest::newRow("plain text past 8 MB in total")
            << QByteArray("application/x-a\napplication/x-b\ntext/html\ntext/plain;charset=utf-8")
            << 3 * 1024 * 1024;
        QTest::newRow("no plain text") << QByteArray("text/html") << 6;
        QTest::newRow("image only") << QByteArray("image/png") << 6;
    }

    void clipboardSelectionIgnoresUnchangedClipboard() {
        QFETCH(QByteArray, types);
        QFETCH(int, size);
        QTemporaryDir dir;
        const QString clipboardFile = dir.path() + "/clipboard";
        QVERIFY(write(clipboardFile, QByteArray(size, 's')));
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile, types)));
        QVERIFY(writeExecutable(dir.path() + "/wl-copy", "#!/bin/bash\ncat >/dev/null\n"));
        QVERIFY(writeExecutable(dir.path() + "/wtype", "#!/bin/bash\n"));
        ScopedEnv pathEnv("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(captureClipboardSelection(ActiveWindow{}).isEmpty());
    }

    void voiceSendPlatformPaste() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("bin"));
        const QString bin = dir.path() + "/bin";
        const QString hyprFile = dir.path() + "/activewindow.json";
        const QString hyprAfter = dir.path() + "/activewindow-after.json";
        const QString hyprTitleAfter = dir.path() + "/activewindow-title-after.json";
        const QString hyprSwitchAfter = dir.path() + "/activewindow-switch-after.json";
        const QString hyprCount = dir.path() + "/hypr-count";
        const QString hyprThreshold = dir.path() + "/hypr-threshold";
        const QString clipboardFile = dir.path() + "/clipboard";
        const QString wtypeLog = dir.path() + "/wtype.log";
        const QString failPaste = dir.path() + "/fail-paste";
        const QString failReturn = dir.path() + "/fail-return";
        const QString mutateAfter = dir.path() + "/mutate-after-paste";
        const QString mutateTitleAfter = dir.path() + "/mutate-title-after-paste";
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));
        QVERIFY(write(hyprAfter, R"({"address":"0xdef","class":"firefox","title":"Chat","pid":4242})"));
        QVERIFY(write(hyprTitleAfter, R"({"address":"0xabc","class":"firefox","title":"Chat*","pid":4242})"));
        QVERIFY(write(clipboardFile, "previous"));
        QVERIFY(writeExecutable(
            bin + "/hyprctl",
            "#!/bin/bash\n"
            "if [ -f '" + hyprThreshold.toUtf8() + "' ]; then\n"
            "  n=$(cat '" + hyprCount.toUtf8() + "' 2>/dev/null || echo 0)\n"
            "  n=$((n+1))\n"
            "  echo $n > '" + hyprCount.toUtf8() + "'\n"
            "  threshold=$(cat '" + hyprThreshold.toUtf8() + "')\n"
            "  if [ \"$n\" -ge \"$threshold\" ]; then cat '" + hyprSwitchAfter.toUtf8() + "'; exit 0; fi\n"
            "fi\n"
            "cat '" + hyprFile.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(bin + "/wl-paste", fakeWlPaste(clipboardFile)));
        QVERIFY(writeExecutable(bin + "/wl-copy",
                                "#!/bin/bash\ncat > '" + clipboardFile.toUtf8() + "'\nexit 0\n"));
        QVERIFY(writeExecutable(
            bin + "/wtype",
            "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + wtypeLog.toUtf8() + "'\n"
            "case \"$*\" in\n"
            "  *Return*) if [ -f '" + failReturn.toUtf8() + "' ]; then exit 1; fi ;;\n"
            "  *) if [ -f '" + failPaste.toUtf8() + "' ]; then exit 1; fi ;;\n"
            "esac\n"
            "if [[ \"$*\" == *\"-k v\"* ]] && [ -f '" + mutateAfter.toUtf8() + "' ]; then\n"
            "  cp '" + hyprAfter.toUtf8() + "' '" + hyprFile.toUtf8() + "'\n"
            "fi\n"
            "if [[ \"$*\" == *\"-k v\"* ]] && [ -f '" + mutateTitleAfter.toUtf8() + "' ]; then\n"
            "  cp '" + hyprTitleAfter.toUtf8() + "' '" + hyprFile.toUtf8() + "'\n"
            "fi\nexit 0\n"));

        MockAtspiBus atspi;
        QString atspiError;
        QVERIFY2(atspi.start(&atspiError), qPrintable(atspiError));
        ScopedEnv pathEnv("PATH", (bin + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv atspiEnv("AT_SPI_BUS_ADDRESS", atspi.address().toUtf8());
        auto readText = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        auto clearWtype = [&] { QFile::remove(wtypeLog); };
        auto resetTarget = [&] {
            QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));
        };
        auto armSwitch = [&](int threshold, const QByteArray &after) {
            QVERIFY(write(hyprSwitchAfter, after));
            QVERIFY(write(hyprThreshold, QByteArray::number(threshold)));
            QFile::remove(hyprCount);
        };
        auto disarmSwitch = [&] {
            QFile::remove(hyprThreshold);
            QFile::remove(hyprSwitchAfter);
            QFile::remove(hyprCount);
        };

        ActiveWindow target = activeWindow();
        QVERIFY(target.valid);
        QCOMPARE(target.address, QStringLiteral("0xabc"));
        QCOMPARE(target.className, QStringLiteral("firefox"));
        const Kivi::ScreenTarget probeTarget{4242, QStringLiteral("firefox"), QStringLiteral("firefox"),
                                             QStringLiteral("Chat")};
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Clear);
        atspi.mock.setFocusedRole(QStringLiteral("password"));
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Sensitive);
        atspi.mock.setFocused(false);
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Unknown);
        atspi.mock.setFocused(true);
        atspi.mock.setFocusedRole(QStringLiteral("text"));

        PasteOptions options;
        options.submit = true;
        options.settleMs = 0;

        clearWtype();
        PasteResult result = pasteToActiveApp(QStringLiteral("plain"), true, target, false);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QStringList wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));

        clearWtype();
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(!result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("sent"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QCOMPARE(wtypeLines.first(), returnKeyArgs());

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xdef","class":"firefox","title":"Chat","pid":4242})"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        PasteOptions strictOnly;
        strictOnly.requireStrictTarget = true;
        strictOnly.settleMs = 0;
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, strictOnly);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"org.keepassxc.KeePassXC","title":"Vault","pid":4242})"));
        target = activeWindow();
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        atspi.mock.setFocusedRole(QStringLiteral("password"));
        atspi.mock.setFocused(true);
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        atspi.mock.setFocusedRole(QStringLiteral("text"));
        atspi.mock.setFocused(false);
        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
        PasteOptions unverifiedOptions = options;
        unverifiedOptions.allowUnverifiedFocus = true;
        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, unverifiedOptions);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());
        clearWtype();
        result = pasteToActiveApp(QString(), true, target, false, unverifiedOptions);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("sent"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QCOMPARE(wtypeLines.first(), returnKeyArgs());
        atspi.mock.setFocused(true);

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        PasteOptions settleOptions = options;
        settleOptions.settleMs = 200;
        settleOptions.allowUnverifiedFocus = true;
        QThread *roleSwitcher = QThread::create([&] {
            for (int i = 0; i < 400; ++i) {
                if (!readText(wtypeLog).isEmpty()) {
                    atspi.mock.setFocusedRole(QStringLiteral("password"));
                    return;
                }
                QThread::msleep(5);
            }
        });
        roleSwitcher->start();
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, settleOptions);
        roleSwitcher->wait();
        delete roleSwitcher;
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        atspi.mock.setFocusedRole(QStringLiteral("text"));
        atspi.mock.setFocused(true);

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"kitty","title":"shell","pid":4242})"));
        target = activeWindow();
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("terminal_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, strictOnly);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-M shift")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));
        clearWtype();
        PasteOptions terminalOptions = options;
        terminalOptions.allowTerminalSubmit = true;
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, terminalOptions);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-M shift")));
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(mutateAfter, "mutate"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QFile::remove(mutateAfter);
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        QVERIFY(write(mutateTitleAfter, "mutate"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QFile::remove(mutateTitleAfter);
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        armSwitch(3, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        armSwitch(2, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        armSwitch(5, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Other","pid":4242})"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(failPaste, "fail"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QVERIFY(!result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("paste_failed"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QFile::remove(failPaste);

        clearWtype();
        QVERIFY(write(failReturn, "fail"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("return_failed"));
        QVERIFY(result.message.contains(QStringLiteral("could not press Enter")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QFile::remove(failReturn);

        clearWtype();
        ActiveWindow unverified = target;
        unverified.address.clear();
        result = pasteToActiveApp(QStringLiteral("hello"), true, unverified, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
    }

    void dictationReplayAndSuspectFinal() {
        QWebSocketServer server(QStringLiteral("kivi-replay"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.bearer = QStringLiteral("replay-token");
        config.replayTakeId = QStringLiteral("12345678-1234-5678-9abc-def012345678");
        config.replayPcm = QByteArray(Kivi::kFrameBytes * 2, 'z');
        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QSignalSpy finalSpy(&session, &DictationSession::finalReceived);
        QSignalSpy failedSpy(&session, &DictationSession::failed);
        QString contextTakeId;
        bool sawProtocolProblem = false;
        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-replay\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            QObject::connect(ws, &QWebSocket::textMessageReceived, &session, [&, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    contextTakeId = object.value(QStringLiteral("client_take_id")).toString();
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-replay\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    if (manifest.value(QStringLiteral("frame_count")).toInt() != 2)
                        sawProtocolProblem = true;
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("final")},
                        {QStringLiteral("formatted_text"), QStringLiteral("polished")},
                        {QStringLiteral("raw_transcript"), QStringLiteral("raw")},
                        {QStringLiteral("formatting_degraded"), true},
                        {QStringLiteral("output_suspect"), true},
                    }).toJson(QJsonDocument::Compact)));
                }
            });
        });
        session.start();
        QTRY_VERIFY_WITH_TIMEOUT(finalSpy.count() + failedSpy.count() >= 1, 5000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(session.errorMessage()));
        QVERIFY(!capture.started);
        QVERIFY(!sawProtocolProblem);
        QCOMPARE(contextTakeId, config.replayTakeId);
        QCOMPARE(finalSpy.first().at(0).toString(), QStringLiteral("polished"));
        QCOMPARE(finalSpy.first().at(1).toString(), QStringLiteral("raw"));
        QCOMPARE(finalSpy.first().at(4).toBool(), true);
        QCOMPARE(finalSpy.first().at(5).toBool(), true);
    }

    void dictationReconnectsAndReplays() {
        QWebSocketServer server(QStringLiteral("kivi-reconnect"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.bearer = QStringLiteral("reconnect-token");
        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QSignalSpy finalSpy(&session, &DictationSession::finalReceived);
        QSignalSpy failedSpy(&session, &DictationSession::failed);
        int connections = 0;
        bool firstAborted = false;
        bool sawEos = false;
        int eosGeneration = -1;
        quint64 expectedSequence = 0;
        QByteArray replayPcm;
        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            const int connection = ++connections;
            const int generation = connection;
            ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("ack")},
                {QStringLiteral("session_id"), QStringLiteral("sess-reconnect")},
                {QStringLiteral("audio_protocols"), QJsonArray{QStringLiteral("addressed_pcm_v1")}},
            }).toJson(QJsonDocument::Compact)));
            QObject::connect(ws, &QWebSocket::textMessageReceived, &session,
                             [&, ws, generation](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("ready")},
                        {QStringLiteral("session_id"), QStringLiteral("sess-reconnect")},
                        {QStringLiteral("audio_protocol"), QStringLiteral("addressed_pcm_v1")},
                        {QStringLiteral("socket_generation"), generation},
                        {QStringLiteral("replay_from_sequence"), 0},
                    }).toJson(QJsonDocument::Compact)));
                } else if (type == QLatin1String("end_of_speech") && generation == 2) {
                    sawEos = true;
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    eosGeneration = manifest.value(QStringLiteral("socket_generation")).toInt();
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), generation},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("final")},
                        {QStringLiteral("formatted_text"), QStringLiteral("reconnected")},
                        {QStringLiteral("raw_transcript"), QStringLiteral("reconnected raw")},
                        {QStringLiteral("formatting_degraded"), false},
                        {QStringLiteral("output_suspect"), false},
                    }).toJson(QJsonDocument::Compact)));
                }
            });
            QObject::connect(ws, &QWebSocket::binaryMessageReceived, &session,
                             [&, ws, connection](const QByteArray &packet) {
                const quint32 generation = qFromBigEndian<quint32>(packet.constData() + 20);
                const quint64 first = qFromBigEndian<quint64>(packet.constData() + 24);
                const quint16 frames = qFromBigEndian<quint16>(packet.constData() + 32);
                if (connection == 1) {
                    if (!firstAborted) {
                        firstAborted = true;
                        ws->abort();
                    }
                    return;
                }
                expectedSequence += frames;
                if (first != expectedSequence - frames || generation != 2)
                    sawEos = false;
                replayPcm.append(packet.mid(34));
            });
        });
        session.start();
        capture.feed(QByteArray(Kivi::kFrameBytes * 2, 'a'));
        QTRY_VERIFY_WITH_TIMEOUT(firstAborted, 4000);
        QTRY_VERIFY_WITH_TIMEOUT(connections >= 2 && expectedSequence >= 2, 4000);
        capture.feed(QByteArray(Kivi::kFrameBytes, 'b'));
        session.stop();
        QTRY_VERIFY_WITH_TIMEOUT(finalSpy.count() + failedSpy.count() >= 1, 5000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(session.errorMessage()));
        QVERIFY(sawEos);
        QCOMPARE(eosGeneration, 2);
        QCOMPARE(replayPcm.size(), Kivi::kFrameBytes * 3);
        QCOMPARE(replayPcm.left(Kivi::kFrameBytes * 2), QByteArray(Kivi::kFrameBytes * 2, 'a'));
        QCOMPARE(replayPcm.mid(Kivi::kFrameBytes * 2), QByteArray(Kivi::kFrameBytes, 'b'));
    }

    void dictationRepairsMissingRange() {
        QWebSocketServer server(QStringLiteral("kivi-repair"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.bearer = QStringLiteral("repair-token");
        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QSignalSpy finalSpy(&session, &DictationSession::finalReceived);
        QSignalSpy failedSpy(&session, &DictationSession::failed);
        int eosCount = 0;
        bool resentMissingFrame = false;
        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-repair\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            QObject::connect(ws, &QWebSocket::textMessageReceived, &session, [&, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-repair\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    ++eosCount;
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    if (eosCount == 1) {
                        ws->sendTextMessage(QStringLiteral(
                            "{\"type\":\"audio_incomplete\",\"socket_generation\":1,"
                            "\"missing_ranges\":[{\"first\":1,\"last\":1}]}"));
                    } else {
                        ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                            {QStringLiteral("type"), QStringLiteral("audio_complete")},
                            {QStringLiteral("socket_generation"), 1},
                            {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                            {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                        }).toJson(QJsonDocument::Compact)));
                        ws->sendTextMessage(QStringLiteral(
                            "{\"type\":\"final\",\"formatted_text\":\"repaired\","
                            "\"raw_transcript\":\"repaired raw\",\"formatting_degraded\":false,"
                            "\"output_suspect\":false}"));
                    }
                }
            });
            QObject::connect(ws, &QWebSocket::binaryMessageReceived, &session, [&](const QByteArray &packet) {
                const quint64 first = qFromBigEndian<quint64>(packet.constData() + 24);
                const quint16 frames = qFromBigEndian<quint16>(packet.constData() + 32);
                if (first == 1 && frames == 1)
                    resentMissingFrame = true;
            });
        });
        session.start();
        capture.feed(QByteArray(Kivi::kFrameBytes * 2, 'r'));
        session.stop();
        QTRY_VERIFY_WITH_TIMEOUT(finalSpy.count() + failedSpy.count() >= 1, 5000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(session.errorMessage()));
        QCOMPARE(finalSpy.count(), 1);
        QCOMPARE(finalSpy.first().at(0).toString(), QStringLiteral("repaired"));
        QVERIFY(resentMissingFrame);
        QCOMPARE(eosCount, 2);
    }

    void dictationLateFinalRecovery() {
        QWebSocketServer server(QStringLiteral("kivi-latefinal"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        FakeJsonServer rest;
        int polls = 0;
        rest.respond = [&](const FakeJsonServer::Request &request) {
            if (!request.path.contains("/v1/sessions/sess-late/final"))
                return FakeJsonServer::Response{404, QByteArrayLiteral("{}")};
            ++polls;
            if (polls == 1)
                return FakeJsonServer::Response{
                    200, QByteArrayLiteral("{\"state\":\"in_progress\",\"retry_after_ms\":500}")};
            return FakeJsonServer::Response{
                200,
                QByteArrayLiteral("{\"state\":\"completed\",\"session_id\":\"sess-late\","
                                  "\"formatted_text\":\"recovered text\",\"raw_transcript\":\"recovered raw\","
                                  "\"formatting_degraded\":false,\"output_suspect\":false}")};
        };
        DictationConfig config;
        config.wsUrl = QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort());
        config.restBaseUrl = rest.url().toString();
        config.bearer = QStringLiteral("late-token");
        FakeAudioCapture capture;
        DictationSession session(config, &capture);
        QSignalSpy finalSpy(&session, &DictationSession::finalReceived);
        QSignalSpy failedSpy(&session, &DictationSession::failed);
        QObject::connect(&server, &QWebSocketServer::newConnection, &session, [&] {
            QWebSocket *ws = server.nextPendingConnection();
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-late\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            QObject::connect(ws, &QWebSocket::textMessageReceived, &session, [&, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-late\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    ws->close(QWebSocketProtocol::CloseCodeNormal);
                }
            });
        });
        session.start();
        capture.feed(QByteArray(Kivi::kFrameBytes, 'c'));
        session.stop();
        QTRY_VERIFY_WITH_TIMEOUT(finalSpy.count() + failedSpy.count() >= 1, 7000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(session.errorMessage()));
        QCOMPARE(finalSpy.count(), 1);
        QCOMPARE(finalSpy.first().at(0).toString(), QStringLiteral("recovered text"));
        QCOMPARE(finalSpy.first().at(1).toString(), QStringLiteral("recovered raw"));
        QCOMPARE(finalSpy.first().at(4).toBool(), false);
        QCOMPARE(finalSpy.first().at(5).toBool(), false);
        QVERIFY(polls >= 2);
        bool sawAuth = false;
        for (const FakeJsonServer::Request &request : rest.requests) {
            if (request.path.contains("/v1/sessions/sess-late/final")
                && request.headers.value("authorization") == "Bearer late-token")
                sawAuth = true;
        }
        QVERIFY(sawAuth);
    }

    void onlyOneServiceOwnsTheSocket() {
        ServiceProfile profile;
        auto first = std::make_unique<KiviDaemon>();
        QVERIFY(first->listen());
        // The socket probe cannot see a service that has not bound yet.
        QVERIFY(QFile::remove(first->socketPath()));
        KiviDaemon second;
        QVERIFY(!second.listen());
        first.reset();
        QVERIFY(second.listen());
    }

    void backendWithoutStarterOnlyReconnects() {
        ServiceProfile profile;
        Backend backend;
        backend.connectToDaemon();
        QTest::qWait(1200);
        QVERIFY(!backend.serviceFailed());
        KiviDaemon daemon;
        QVERIFY(daemon.listen());
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 2500);
    }

    void windowRestartsDeadService() {
        ServiceProfile profile;
        std::unique_ptr<KiviDaemon> daemon;
        int starts = 0;
        Backend backend;
        backend.keepServiceRunning(
            [&] {
                ++starts;
                daemon = std::make_unique<KiviDaemon>();
                return daemon->listen();
            },
            100);
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 2000);
        QCOMPARE(starts, 1);

        daemon.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 2000);
        QCOMPARE(starts, 2);
        QVERIFY(!backend.serviceFailed());
    }

    void windowBacksOffFromCrashingService() {
        ServiceProfile profile;
        std::unique_ptr<KiviDaemon> daemon;
        QList<qint64> starts;
        QElapsedTimer clock;
        clock.start();
        Backend backend;
        backend.keepServiceRunning(
            [&] {
                starts << clock.elapsed();
                daemon = std::make_unique<KiviDaemon>();
                return daemon->listen();
            },
            100);
        backend.connectToDaemon();
        const auto crash = [&] {
            if (!QTest::qWaitFor([&] { return backend.connected(); }, 4000))
                return false;
            daemon.reset();
            return QTest::qWaitFor([&] { return !backend.connected(); }, 2000);
        };
        for (int i = 0; i < 4; ++i)
            QVERIFY(crash());
        QCOMPARE(starts.size(), 4);
        QVERIFY2(starts[2] - starts[1] >= 180, qPrintable(QString::number(starts[2] - starts[1])));
        QVERIFY2(starts[3] - starts[2] >= 380, qPrintable(QString::number(starts[3] - starts[2])));
        QVERIFY(backend.serviceFailed());

        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 4000);
        QTest::qWait(1700);
        QVERIFY(crash());
        QVERIFY(crash());
        QTRY_COMPARE_WITH_TIMEOUT(starts.size(), 7, 4000);
        QVERIFY2(starts[6] - starts[5] < 1200, qPrintable(QString::number(starts[6] - starts[5])));
    }

    void windowSaysServiceCannotStart() {
        ServiceProfile profile;
        std::unique_ptr<KiviDaemon> daemon;
        bool startable = false;
        Translator translator(profile.dir.path() + "/language");
        Theme theme(profile.dir.path() + "/theme");
        Backend backend;
        backend.keepServiceRunning(
            [&] {
                if (!startable)
                    return false;
                daemon = std::make_unique<KiviDaemon>();
                return daemon->listen();
            },
            100);
        backend.connectToDaemon();
        QQmlApplicationEngine engine;
        QQuickWindow *window = loadMain(engine, translator, theme, backend);
        QVERIFY(window);
        QQuickItem *status = item(window->contentItem(), QStringLiteral("serviceStatus"));
        QVERIFY(status);

        QTRY_COMPARE_WITH_TIMEOUT(status->property("text").toString(),
                                  QStringLiteral("The Kivi service could not be started. Trying again…"), 2000);
        startable = true;
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 4000);
        QVERIFY(!backend.serviceFailed());
        QVERIFY(!status->isVisible());
    }

    void microphoneListFailureIsShown() {
        ServiceProfile profile;
        const QString mode = profile.dir.path() + "/mode";
        QVERIFY(write(mode, "down"));
        QVERIFY(writeExecutable(profile.dir.path() + "/pactl",
                                "#!/bin/bash\n"
                                "case $(<'" + mode.toUtf8() + "') in\n"
                                "down) echo 'Connection failure: Connection refused' >&2; exit 1 ;;\n"
                                "nomic) [[ $1 == -f ]] && echo '[{\"name\":\"sink.monitor\"}]'; exit 0 ;;\n"
                                "halfway) [[ $1 == -f ]] && echo '[]' && exit 0; exit 1 ;;\n"
                                "mic) [[ $1 == -f ]] && echo '[{\"name\":\"usb\",\"description\":\"USB mic\"}]'; exit 0 ;;\n"
                                "esac\n"));
        ScopedEnv path("PATH", (profile.dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        Translator translator(profile.dir.path() + "/language");
        Theme theme(profile.dir.path() + "/theme");
        Backend backend;
        QQmlApplicationEngine engine;
        QQuickWindow *window = loadMain(engine, translator, theme, backend);
        QVERIFY(window);
        window->setProperty("page", 2);
        QQuickItem *error = item(window->contentItem(), QStringLiteral("microphoneListError"));
        QVERIFY(error);
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);
        QCOMPARE(error->property("text").toString(), QStringLiteral("Could not read the microphone list."));

        QVERIFY(write(mode, "mic"));
        backend.refreshAudioDevices();
        QCOMPARE(backend.audioDevices().size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "down"));
        backend.refreshAudioDevices();
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);

        QVERIFY(write(mode, "nomic"));
        backend.refreshAudioDevices();
        QCOMPARE(backend.audioDevices().size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "halfway"));
        backend.refreshAudioDevices();
        QVERIFY(!backend.audioDevicesFailed());
    }
};

QTEST_MAIN(KiviTests)
#include "kivi_tests.moc"
