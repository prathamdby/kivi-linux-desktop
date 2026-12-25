// The socket between the window and the service.

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

#include "ui/backend.h"
#include "ipc/control.h"
#include "service/daemon.h"

#include "support/fake_servers.h"
#include "support/files.h"
#include "support/harness.h"

using namespace support;

class IpcTests : public QObject {
    Q_OBJECT

private slots:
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
};

QTEST_MAIN(IpcTests)
#include "ipc_tests.moc"
