#pragma once

#include "ipc/client.h"
#include "ipc/server.h"
#include "ui/models/models.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdlib>
#include <functional>

namespace window_test {

inline QJsonObject defaultSettings()
{
    return QJsonObject{
        {QStringLiteral("languageHint"), QString()},
        {QStringLiteral("stylePreset"), QString()},
        {QStringLiteral("appearance"), QStringLiteral("system")},
        {QStringLiteral("autoPaste"), true},
        {QStringLiteral("voiceSendEnabled"), false},
        {QStringLiteral("voiceSendTrigger"), QStringLiteral("send")},
        {QStringLiteral("voiceSendAutoStop"), true},
        {QStringLiteral("voiceSendPressEnter"), true},
        {QStringLiteral("voiceSendAllowTerminals"), false},
        {QStringLiteral("voiceSendAllowUnverifiedFocus"), false},
        {QStringLiteral("screenContext"), false},
        {QStringLiteral("clipboardHistory"), false},
        {QStringLiteral("incognito"), false},
        {QStringLiteral("retainFailedTakeAudio"), true},
        {QStringLiteral("idleTimeoutSecs"), 180},
        {QStringLiteral("pillVisibility"), QStringLiteral("show")},
        {QStringLiteral("pillPosition"), QStringLiteral("bottom")},
        {QStringLiteral("pillScale"), 1.3},
        {QStringLiteral("sounds"), true},
        {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
        {QStringLiteral("inputDevice"), QString()},
    };
}

inline QJsonObject state(bool signedIn = false)
{
    return QJsonObject{
        {QStringLiteral("signedIn"), signedIn},
        {QStringLiteral("email"), signedIn ? QStringLiteral("demo@example.com") : QString()},
        {QStringLiteral("name"), signedIn ? QStringLiteral("Demo User") : QString()},
        {QStringLiteral("phase"), QStringLiteral("idle")},
        {QStringLiteral("partial"), QString()},
        {QStringLiteral("lastText"), QString()},
        {QStringLiteral("lastRaw"), QString()},
        {QStringLiteral("error"), QString()},
        {QStringLiteral("outputWarning"), QString()},
        {QStringLiteral("lastTakeStatus"), QString()},
        {QStringLiteral("lastTakeRetryable"), false},
        {QStringLiteral("lastTakeId"), QString()},
        {QStringLiteral("retrying"), false},
        {QStringLiteral("pendingEmail"), QString()},
        {QStringLiteral("otpSent"), false},
        {QStringLiteral("busy"), false},
        {QStringLiteral("oauthPending"), false},
        {QStringLiteral("settings"), defaultSettings()},
    };
}

inline QJsonObject stateWithSettings(const QJsonObject &settings, bool signedIn = true)
{
    QJsonObject value = state(signedIn);
    QJsonObject merged = defaultSettings();
    for (auto it = settings.begin(); it != settings.end(); ++it)
        merged.insert(it.key(), it.value());
    value.insert(QStringLiteral("settings"), merged);
    return value;
}

inline bool replyOk(Reply reply, const QJsonObject &result = {})
{
    reply(true, result, {});
    return true;
}

inline bool replyFail(Reply reply, const QString &text)
{
    reply(false, {}, Message::text(text));
    return true;
}

// A real service socket. Commands are recorded when the server reads them.
struct Service {
    enum class Mode { Live, Down, Outdated };

    struct Request {
        QString command;
        QJsonObject params;
    };
    struct Held {
        Reply reply;
        bool ok = true;
        QJsonObject result;
        Message error;
    };

    explicit Service(Mode mode = Mode::Live) : mode(mode) {
        path = dir.path() + QStringLiteral("/kivi.sock");
        ::setenv("KIVI_SOCKET_PATH", path.toUtf8().constData(), 1);
        QObject::connect(&rawServer, &QLocalServer::newConnection, &client, [this] { acceptRaw(); });
        if (mode == Mode::Down)
            return;
        if (mode == Mode::Outdated) {
            rawProtocol = 3;
            rawVersion = QStringLiteral("9.9.9");
            if (!rawServer.listen(path))
                return;
            client.connectToService();
            ready = QTest::qWaitFor([this] { return client.outdated(); }, 2000);
            return;
        }
        server = std::make_unique<kivi::ipc::Server>();
        bind(*server);
        if (!server->listen(path))
            return;
        client.connectToService();
        ready = QTest::qWaitFor([this] { return client.connected(); }, 2000);
    }

    Mode mode;
    QTemporaryDir dir;
    QString path;
    QLocalServer rawServer;
    std::unique_ptr<kivi::ipc::Server> server;
    kivi::ipc::Client client{QStringLiteral("window")};
    QList<Request> requests;
    QList<Held> held;
    std::function<bool(const QString &, const QJsonObject &, Reply)> handler;
    bool ready = false;

    void publish(const QString &topic, const QJsonObject &payload) {
        if (server)
            server->publish(topic, payload);
    }

    void closeServer() { server.reset(); }

    bool listen() {
        server = std::make_unique<kivi::ipc::Server>();
        bind(*server);
        return server->listen(path);
    }

    // Replace whatever is listening with a newer service, and send nothing after hello.
    bool listenNewer() {
        server.reset();
        rawProtocol = 3;
        rawVersion = QStringLiteral("9.9.9");
        rawBuffers.clear();
        rawReplied.clear();
        if (rawServer.isListening())
            rawServer.close();
        QLocalServer::removeServer(path);
        return rawServer.listen(path);
    }

    // The next hello is this process's protocol, so an outdated client can connect.
    void acceptCurrentProtocol() {
        rawProtocol = kivi::ipc::kProtocol;
        rawVersion = QCoreApplication::applicationVersion();
        rawBuffers.clear();
        rawReplied.clear();
        const auto sockets = rawServer.findChildren<QLocalSocket *>();
        for (QLocalSocket *socket : sockets)
            socket->abort();
    }

    void hold(Reply reply, bool ok = true, const QJsonObject &result = {}, const QString &error = {}) {
        held.append(Held{std::move(reply), ok, result, error.isEmpty() ? Message{} : Message::text(error)});
    }

    void releaseOne(int index = 0) {
        if (index < 0 || index >= held.size())
            return;
        const Held item = held.takeAt(index);
        if (item.reply)
            item.reply(item.ok, item.result, item.error);
    }

    void releaseAll() {
        const auto pending = held;
        held.clear();
        for (const Held &item : pending) {
            if (item.reply)
                item.reply(item.ok, item.result, item.error);
        }
    }

    QList<QString> commands() const {
        QList<QString> names;
        for (const Request &request : requests)
            names.append(request.command);
        return names;
    }

    int count(const QString &command) const { return commands().count(command); }

    QJsonObject lastParams(const QString &command) const {
        for (int index = requests.size() - 1; index >= 0; --index) {
            if (requests.at(index).command == command)
                return requests.at(index).params;
        }
        return {};
    }

private:
    void bind(kivi::ipc::Server &target) {
        static const char *const names[] = {
            "google_signin", "google_cancel", "otp_request", "otp_verify", "login_password", "sign_out",
            "start", "stop", "cancel", "settings_set", "clear_error",
            "history_list", "history_delete", "history_clear", "take_retry", "take_retry_all",
            "shortcuts_list", "shortcuts_create", "shortcuts_update", "shortcuts_delete",
            "memory_get", "memory_create", "memory_update", "memory_delete", "memory_add_alias",
            "memory_delete_alias", "memory_set_learning", "memory_restore",
            "styles_get", "styles_set_romanize", "styles_set_persona_card", "styles_assign_app",
            "styles_set_app_tone", "styles_reset_app", "styles_undo_app_reset", "styles_apply_app_to_style",
            "styles_save_rules", "privacy_get", "privacy_set_retention", "privacy_schedule_deletion",
            "privacy_cancel_deletion", "privacy_set_org_policy", "usage_get", "clipboard_get",
            "clipboard_copy", "clipboard_remove", "clipboard_clear", "desktop_request_access",
        };
        for (const char *name : names) {
            target.on(QString::fromUtf8(name), kivi::ipc::Access::App,
                      [this](const QJsonObject &request, Reply reply) { handle(request, std::move(reply)); });
        }
    }

    void handle(const QJsonObject &request, Reply reply) {
        QJsonObject params = request;
        const QString command = params.value(QStringLiteral("command")).toString();
        params.remove(QStringLiteral("id"));
        params.remove(QStringLiteral("command"));
        requests.append(Request{command, params});
        if (handler && handler(command, params, reply))
            return;
        reply(true, {}, {});
    }

    void acceptRaw() {
        while (QLocalSocket *socket = rawServer.nextPendingConnection())
            QObject::connect(socket, &QLocalSocket::readyRead, &client, [this, socket] { readRaw(socket); });
    }

    void readRaw(QLocalSocket *socket) {
        if (!socket || rawReplied.contains(socket))
            return;
        rawBuffers[socket].append(socket->readAll());
        const int newline = rawBuffers[socket].indexOf('\n');
        if (newline < 0)
            return;
        const QJsonObject hello = QJsonDocument::fromJson(rawBuffers[socket].left(newline)).object();
        const QJsonObject line{
            {QStringLiteral("id"), hello.value(QStringLiteral("id"))},
            {QStringLiteral("ok"), true},
            {QStringLiteral("result"),
             QJsonObject{{QStringLiteral("protocol"), rawProtocol}, {QStringLiteral("version"), rawVersion}}},
        };
        socket->write(QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n');
        socket->flush();
        rawReplied.insert(socket);
        QObject::disconnect(socket, &QLocalSocket::readyRead, &client, nullptr);
    }

    QHash<QLocalSocket *, QByteArray> rawBuffers;
    QSet<QLocalSocket *> rawReplied;
    int rawProtocol = 3;
    QString rawVersion = QStringLiteral("9.9.9");
};

inline QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

inline QQuickItem *ancestorWithProperty(QQuickItem *from, const char *property) {
    for (QQuickItem *item = from; item; item = item->parentItem()) {
        const QMetaObject *meta = item->metaObject();
        if (meta->indexOfProperty(property) >= 0)
            return item;
    }
    return nullptr;
}

struct WindowFixture {
    explicit WindowFixture(const QString &dir, Service::Mode mode = Service::Mode::Live)
        : service(mode), models(service.client), translator(dir + "/language"), theme(dir + "/theme", nullptr) {
        QCoreApplication::installTranslator(&translator);
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        models.install(engine.rootContext());
    }
    ~WindowFixture() {
        if (window) {
            window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
            QTest::qWait(100);
        }
        QCoreApplication::removeTranslator(&translator);
    }

    bool open(const QJsonObject &initialState) {
        if (service.mode == Service::Mode::Live) {
            if (!service.client.connected())
                return false;
            QSignalSpy arrived(&service.client, &kivi::ipc::Client::event);
            service.publish(QStringLiteral("state"), initialState);
            if (!QTest::qWaitFor([&] { return arrived.count() >= 1; }, 2000))
                return false;
        } else if (service.mode == Service::Mode::Outdated && !service.client.outdated()) {
            return false;
        }
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    void emitState(const QJsonObject &value) { service.publish(QStringLiteral("state"), value); }

    Service service;
    kivi::ui::Models models;
    Translator translator;
    kivi::ui::Theme theme;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

} // namespace window_test
