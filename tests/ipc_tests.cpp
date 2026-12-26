// The socket between the window and the service.

#include "account/account.h"
#include "core/paths.h"
#include "ipc/client.h"
#include "ipc/oneshot.h"
#include "ipc/protocol.h"
#include "service/service.h"
#include "take/controller.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QtTest>

#include <memory>

#include "support/fake_desktop_port.h"
#include "support/harness.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

std::unique_ptr<kivi::service::Service> makeService() {
    kivi::service::Config config;
    config.makeDesktop = [] { return std::make_unique<FakeDesktopPort>(); };
    config.makeAccount = [](const kivi::service::AccountParts &parts) {
        return std::make_unique<kivi::account::Account>(parts.endpoints, parts.timings, parts.history,
                                                        parts.recordings, parts.clipboard, parts.textRing,
                                                        parts.notices);
    };
    config.makeTake = [](const kivi::service::TakeParts &parts) {
        return std::make_unique<kivi::take::Controller>(kivi::take::Services{
            parts.settings, parts.history, parts.recordings, parts.clipboard, parts.account, parts.desktop,
            parts.notices, parts.timings, {}, parts.playCue, parts.setDictating});
    };
    return std::make_unique<kivi::service::Service>(std::move(config));
}

// The service accepts on this thread, so a wait has to turn the event loop.
class Lines {
public:
    explicit Lines(QLocalSocket *socket) : m_socket(socket) {}

    QJsonObject next(int timeoutMs = 2000) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            m_buffer.append(m_socket->readAll());
            m_pending.append(kivi::ipc::takeLines(m_buffer));
            if (!m_pending.isEmpty())
                return m_pending.takeFirst();
            if (m_socket->state() == QLocalSocket::ConnectedState)
                m_socket->waitForReadyRead(20);
        }
        return {};
    }

private:
    QLocalSocket *m_socket;
    QByteArray m_buffer;
    QList<QJsonObject> m_pending;
};

bool connectSocket(QLocalSocket &socket) {
    socket.connectToServer(KiviPaths::socketPath());
    QElapsedTimer timer;
    timer.start();
    while (socket.state() != QLocalSocket::ConnectedState && timer.elapsed() < 2000) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        socket.waitForConnected(20);
    }
    return socket.state() == QLocalSocket::ConnectedState;
}

QJsonObject replyFor(Lines &lines, int id) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 2000) {
        const QJsonObject line = lines.next(2000 - timer.elapsed());
        if (line.isEmpty())
            return {};
        if (line.contains(u"ok"_s) && line.value(u"id"_s) == QJsonValue(id))
            return line;
    }
    return {};
}

QJsonObject ask(const QString &command, const QJsonObject &params, int id) {
    QLocalSocket socket;
    if (!connectSocket(socket))
        return {};
    Lines lines(&socket);
    kivi::ipc::writeLine(socket, {{u"id"_s, 1},
                                  {u"command"_s, u"hello"_s},
                                  {u"protocol"_s, kivi::ipc::kProtocol},
                                  {u"version"_s, QCoreApplication::applicationVersion()},
                                  {u"role"_s, u"window"_s}});
    if (!replyFor(lines, 1).value(u"ok"_s).toBool())
        return {};
    QJsonObject request = params;
    request.insert(u"id"_s, id);
    request.insert(u"command"_s, command);
    kivi::ipc::writeLine(socket, request);
    return replyFor(lines, id);
}

} // namespace

class IpcTests : public QObject {
    Q_OBJECT

private slots:
    void daemonAnswersItemCommandsWithTheRequestId() {
        DaemonHarness app;
        QVERIFY(app.start());

        QJsonObject reply = ask(u"history_delete"_s, {{u"takeId"_s, u"take-1"_s}}, 7);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"id"_s).toInt(), 7);
        QVERIFY(!reply.value(u"id"_s).isString());

        reply = ask(u"history_delete"_s, {{u"takeId"_s, u"take-1"_s}}, 8);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"id"_s), QJsonValue(8));
    }

    void itemEditFinishesAgainstDaemonWithoutRequestIds() {
        QTemporaryDir dir;
        const QString socketPath = dir.path() + u"/control.sock"_s;
        ScopedEnv socketEnv("KIVI_SOCKET_PATH", socketPath.toUtf8());
        QLocalServer daemon;
        QVERIFY(daemon.listen(socketPath));

        kivi::ipc::Client client;
        bool finished = false;
        bool accepted = false;
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.hasPendingConnections(), 2000);
        QLocalSocket *peer = daemon.nextPendingConnection();
        Lines lines(peer);

        const QJsonObject hello = lines.next();
        QCOMPARE(hello.value(u"command"_s).toString(), u"hello"_s);
        const QJsonObject greeted{{u"protocol"_s, kivi::ipc::kProtocol},
                                  {u"version"_s, QCoreApplication::applicationVersion()}};
        kivi::ipc::writeLine(*peer, {{u"id"_s, hello.value(u"id"_s)}, {u"ok"_s, true}, {u"result"_s, greeted}});
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);

        QObject context;
        client.request(u"shortcuts_update"_s,
                       {{u"itemId"_s, u"s1"_s},
                        {u"trigger"_s, u"sign off"_s},
                        {u"replacement"_s, u"Regards"_s}},
                       &context, [&](bool ok, const QJsonObject &, const Message &) {
                           finished = true;
                           accepted = ok;
                       });

        const QJsonObject sent = lines.next();
        QCOMPARE(sent.value(u"command"_s).toString(), u"shortcuts_update"_s);
        QCOMPARE(sent.value(u"itemId"_s).toString(), u"s1"_s);
        QVERIFY(sent.value(u"id"_s).isDouble());
        kivi::ipc::writeLine(*peer, {{u"id"_s, sent.value(u"id"_s)}, {u"ok"_s, true}, {u"result"_s, QJsonObject{}}});

        QTRY_VERIFY_WITH_TIMEOUT(finished, 2000);
        QVERIFY(accepted);
    }

    void daemonControlAndWindow() {
        DaemonHarness app;
        QVERIFY(app.start());

        bool ok = false;
        QJsonObject response = kivi::ipc::requestSync(u"status"_s, {}, &ok, 1500);
        QVERIFY2(ok, qPrintable(response.value(u"error"_s).toString()));
        QJsonObject state = response.value(u"result"_s).toObject();
        QVERIFY(!state.value(u"signedIn"_s).toBool());
        QCOMPARE(state.value(u"phase"_s).toString(), u"idle"_s);

        const QJsonObject settings{
            {u"languageHint"_s, u"hi-IN"_s},
            {u"appearance"_s, u"light"_s},
            {u"incognito"_s, true},
            {u"idleTimeoutSecs"_s, 300},
            {u"pillVisibility"_s, u"auto"_s},
            {u"pillPosition"_s, u"top"_s},
            {u"pillScale"_s, 1.5},
            {u"sounds"_s, false},
            {u"autoPaste"_s, false},
            {u"voiceSendEnabled"_s, true},
            {u"voiceSendTrigger"_s, u"Send now!"_s},
            {u"voiceSendAutoStop"_s, false},
            {u"voiceSendPressEnter"_s, false},
            {u"voiceSendAllowTerminals"_s, true},
            {u"voiceSendAllowUnverifiedFocus"_s, true},
            {u"screenContext"_s, true},
            {u"clipboardHistory"_s, true},
            {u"retainFailedTakeAudio"_s, false},
            {u"audioWhenDictating"_s, u"keepPlaying"_s},
        };
        QVERIFY(app.call(u"settings_set"_s, {{u"settings"_s, settings}}, &response));
        state = response.value(u"result"_s).toObject();
        const auto setting = [&](const char *key) {
            return state.value(u"settings"_s).toObject().value(QLatin1String(key));
        };
        QCOMPARE(setting("languageHint").toString(), u"hi-IN"_s);
        QCOMPARE(setting("autoPaste").toBool(), false);
        QCOMPARE(setting("voiceSendEnabled").toBool(), true);
        QCOMPARE(setting("voiceSendTrigger").toString(), u"Send now"_s);
        QCOMPARE(setting("voiceSendAutoStop").toBool(), false);
        QCOMPARE(setting("voiceSendPressEnter").toBool(), false);
        QCOMPARE(setting("voiceSendAllowTerminals").toBool(), true);
        QCOMPARE(setting("voiceSendAllowUnverifiedFocus").toBool(), true);
        QCOMPARE(setting("screenContext").toBool(), true);
        QCOMPARE(setting("clipboardHistory").toBool(), true);
        QCOMPARE(setting("appearance").toString(), u"light"_s);
        QCOMPARE(setting("incognito").toBool(), true);
        QCOMPARE(setting("idleTimeoutSecs").toInt(), 300);
        QCOMPARE(setting("pillVisibility").toString(), u"auto"_s);
        QCOMPARE(setting("pillPosition").toString(), u"top"_s);
        QCOMPARE(setting("sounds").toBool(), false);
        QCOMPARE(setting("audioWhenDictating").toString(), u"keepPlaying"_s);

        const QJsonObject invalidTrigger{{u"voiceSendEnabled"_s, true}, {u"voiceSendTrigger"_s, u"!!!"_s}};
        QVERIFY(app.call(u"settings_set"_s, {{u"settings"_s, invalidTrigger}}, &response));
        state = response.value(u"result"_s).toObject();
        QCOMPARE(state.value(u"settings"_s).toObject().value(u"voiceSendTrigger"_s).toString(), u"Send now"_s);
        QCOMPARE(state.value(u"settings"_s).toObject().value(u"voiceSendEnabled"_s).toBool(), true);

        QVERIFY(app.call(u"google_cancel"_s, {}, &response));
        QVERIFY(!app.call(u"usage_get"_s, {}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to view your plan and usage."_s);
        QVERIFY(!response.value(u"result"_s).toObject().value(u"oauthPending"_s).toBool());

        const QStringList clipboardCommands{u"clipboard_get"_s, u"clipboard_remove"_s, u"clipboard_clear"_s,
                                            u"clipboard_copy"_s};
        for (const QString &command : clipboardCommands) {
            QVERIFY(!app.call(command, {{u"text"_s, u"clip"_s}, {u"source"_s, u"general"_s}}, &response));
            QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage clipboard history."_s);
        }
        response = kivi::ipc::requestSync(u"clipboard_record"_s,
                                          {{u"text"_s, u"clip"_s}, {u"source"_s, u"general"_s}}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage clipboard history."_s);

        QVERIFY(!app.call(u"shortcuts_list"_s, {}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage spoken shortcuts."_s);
        response = kivi::ipc::requestSync(u"edit_start"_s, {}, &ok, 1500);
        QVERIFY(!ok);
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in with your Sarvam account first."_s);
        QVERIFY(!app.call(u"memory_get"_s, {}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage memory."_s);
        QVERIFY(!app.call(u"privacy_get"_s, {}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage privacy and data."_s);
        QVERIFY(!app.call(u"styles_get"_s, {}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage styles."_s);
        QVERIFY(!app.call(u"styles_save_rules"_s, {{u"rules"_s, QJsonArray{}}}, &response));
        QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage styles."_s);
        for (const QString &command : {u"styles_set_app_tone"_s, u"styles_reset_app"_s, u"styles_undo_app_reset"_s,
                                       u"styles_apply_app_to_style"_s}) {
            QVERIFY(!app.call(command,
                              {{u"bundleId"_s, u"app"_s},
                               {u"personaSlug"_s, u"global"_s},
                               {u"card"_s, u"formal"_s}},
                              &response));
            QCOMPARE(response.value(u"error"_s).toString(), u"Sign in to manage styles."_s);
        }
    }

    void onlyOneServiceOwnsTheSocket() {
        DaemonHarness profile;
        auto first = makeService();
        QVERIFY(first->listen());
        QVERIFY(QFile::remove(KiviPaths::socketPath()));
        auto second = makeService();
        QVERIFY(!second->listen());
        first.reset();
        QVERIFY(second->listen());
    }

    void backendWithoutStarterOnlyReconnects() {
        DaemonHarness profile;
        kivi::ipc::Client client;
        client.connectToService();
        QElapsedTimer clock;
        clock.start();
        QTRY_VERIFY(clock.elapsed() >= 1200);
        QVERIFY(!client.serviceFailed());
        auto service = makeService();
        QVERIFY(service->listen());
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2500);
    }

    void windowRestartsDeadService() {
        DaemonHarness profile;
        std::unique_ptr<kivi::service::Service> service;
        int starts = 0;
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                ++starts;
                service = makeService();
                return service->listen();
            },
            100);
        client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QCOMPARE(starts, 1);

        service.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!client.connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 2000);
        QCOMPARE(starts, 2);
        QVERIFY(!client.serviceFailed());
    }

    void windowBacksOffFromCrashingService() {
        DaemonHarness profile;
        std::unique_ptr<kivi::service::Service> service;
        QList<qint64> starts;
        QElapsedTimer clock;
        clock.start();
        kivi::ipc::Client client;
        client.keepServiceRunning(
            [&] {
                starts << clock.elapsed();
                service = makeService();
                return service->listen();
            },
            100);
        client.connectToService();
        const auto crash = [&] {
            if (!QTest::qWaitFor([&] { return client.connected(); }, 4000))
                return false;
            service.reset();
            return QTest::qWaitFor([&] { return !client.connected(); }, 2000);
        };
        for (int i = 0; i < 4; ++i)
            QVERIFY(crash());
        QCOMPARE(starts.size(), 4);
        QVERIFY2(starts[2] - starts[1] >= 180, qPrintable(QString::number(starts[2] - starts[1])));
        QVERIFY2(starts[3] - starts[2] >= 380, qPrintable(QString::number(starts[3] - starts[2])));
        QVERIFY(client.serviceFailed());

        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 4000);
        const qint64 settled = clock.elapsed();
        QTRY_VERIFY(clock.elapsed() - settled >= 1700);
        QVERIFY(crash());
        QVERIFY(crash());
        QTRY_COMPARE_WITH_TIMEOUT(starts.size(), 7, 4000);
        QVERIFY2(starts[6] - starts[5] < 1200, qPrintable(QString::number(starts[6] - starts[5])));
    }
};

QTEST_GUILESS_MAIN(IpcTests)
#include "ipc_tests.moc"
