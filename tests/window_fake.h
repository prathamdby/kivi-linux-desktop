#pragma once

#include "ui/models/models.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QTimer>
#include <QtTest>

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

class FakeClient : public kivi::ui::ServiceClient {
public:
    struct Request {
        QString command;
        QJsonObject params;
    };
    struct Answer {
        bool ok = true;
        QJsonObject result;
        QString error;
        bool hold = false;
    };

    bool isConnected = true;
    bool isFailed = false;
    bool isOutdated = false;
    QList<Request> requests;
    std::function<Answer(const QString &, const QJsonObject &)> handler;

    bool connected() const override { return isConnected; }
    bool serviceFailed() const override { return isFailed; }
    bool outdated() const override { return isOutdated; }

    void request(const QString &command, const QJsonObject &params, QObject *context, Reply reply) override {
        requests.append({command, params});
        Answer answer = handler ? handler(command, params) : Answer{};
        if (answer.hold) {
            held.append([this, context = QPointer<QObject>(context), answer, reply] {
                QTimer::singleShot(0, this, [context, answer, reply] {
                    if (context)
                        reply(answer.ok, answer.result, answer.error);
                });
            });
            return;
        }
        const QPointer<QObject> guard(context);
        QTimer::singleShot(0, this, [guard, answer, reply] {
            if (guard)
                reply(answer.ok, answer.result, answer.error);
        });
    }

    void setConnected(bool on) {
        isConnected = on;
        emit connectionChanged();
    }

    void setServiceFailed(bool on) {
        isFailed = on;
        emit connectionChanged();
    }

    void setOutdated(bool on) {
        isOutdated = on;
        emit connectionChanged();
    }

    void emitEvent(const QString &topic, const QJsonObject &payload) { emit event(topic, payload); }

    void releaseOne(int index = 0) {
        if (index < 0 || index >= held.size())
            return;
        const auto release = held.takeAt(index);
        release();
    }

    void releaseAll() {
        const auto pending = held;
        held.clear();
        for (const auto &release : pending)
            release();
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

    QList<std::function<void()>> held;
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
    explicit WindowFixture(const QString &dir) : translator(dir + "/language"), theme(dir + "/theme") {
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
        client.emitEvent(QStringLiteral("state"), initialState);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    void emitState(const QJsonObject &value) { client.emitEvent(QStringLiteral("state"), value); }

    FakeClient client;
    kivi::ui::Models models{&client};
    Translator translator;
    Theme theme;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

} // namespace window_test
