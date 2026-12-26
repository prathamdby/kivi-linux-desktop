// Takes, retries and deletions through a running service.

#include "take/wire.h"

#include "support/fake_servers.h"
#include "support/harness.h"

#include <QJsonArray>
#include <QtTest>

using namespace support;

namespace {

QString field(DaemonHarness &app, const char *key) {
    return app.state().value(QLatin1String(key)).toString();
}

bool flag(DaemonHarness &app, const char *key) {
    return app.state().value(QLatin1String(key)).toBool();
}

QByteArray completedDeletion(const QString &id, int offsetSecs, const QString &org = {},
                             const QString &workspace = {}) {
    QJsonObject receipt{{"id", id},
                        {"user_id", "user-1"},
                        {"completed_at", QDateTime::currentDateTimeUtc().addSecs(offsetSecs).toString(Qt::ISODateWithMs)},
                        {"status", "completed"}};
    if (!org.isEmpty())
        receipt.insert("org_id", org);
    if (!workspace.isEmpty())
        receipt.insert("workspace_id", workspace);
    return compactJson({{"latest_completed_deletion", receipt}});
}

FakeSarvam::Response heldPreview(const QString &formatted) {
    return {200, compactJson({{"formatted", formatted}, {"formatting_degraded", false}, {"output_suspect", false}}), 0,
            true};
}

bool enableVoiceSend(DaemonHarness &app, const QJsonObject &extra = {}) {
    QJsonObject settings{{"autoPaste", true},
                         {"voiceSendEnabled", true},
                         {"voiceSendTrigger", "send"},
                         {"voiceSendAutoStop", true},
                         {"voiceSendPressEnter", true},
                         {"voiceSendAllowTerminals", false},
                         {"voiceSendAllowUnverifiedFocus", false}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        settings.insert(it.key(), it.value());
    return app.call("settings_set", {{"settings", settings}});
}

FakeSarvam::Response claimedJwt(const FakeSarvam::Request &request, int delayMs = 700, bool hold = false) {
    if (request.path != "/api/v2/auth/jwt")
        return {};
    const QString expires = QDateTime::currentDateTimeUtc().addSecs(30).toString(Qt::ISODateWithMs);
    const QString token = fakeOrgJwt({{"org_id", "org-1"}, {"workspace_id", "workspace-1"}});
    return {200, compactJson({{"token", token}, {"expires_at", expires}}), delayMs, hold};
}

bool untilListening(DaemonHarness &app) {
    app.service.sawContext = false;
    if (!app.call("start"))
        return false;
    return QTest::qWaitFor(
        [&] { return app.service.client && app.service.sawContext && field(app, "phase") == "listening"; }, 4000);
}

void say(DaemonHarness &app, const QString &text) {
    app.service.client->sendTextMessage(QStringLiteral(R"({"type":"interim","text":"%1"})").arg(text));
}

} // namespace

class TakeFlowTests : public QObject {
    Q_OBJECT

private slots:
    void voiceSendDaemonPolicy() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QVERIFY(app.start());
        QVERIFY(app.state().value("signedIn").toBool());
        QVERIFY(enableVoiceSend(app));
        app.desktop().copied.clear();

        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Hello, hello, hello, send."); };
        QVERIFY(untilListening(app));
        say(app, "hello, hello, hello, send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "phase"), "idle", 4000);
        QCOMPARE(field(app, "lastText"), "Hello, hello, hello");
        QVERIFY(field(app, "outputWarning").isEmpty());
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Hello, hello, hello");
        QVERIFY(app.desktop().deliveries.first().pressReturn);
        QVERIFY(app.desktop().copied.isEmpty());
        QCOMPARE(app.history().first().toObject().value("formatted_text").toString(), "Hello, hello, hello");

        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Hello there"); };
        QVERIFY(untilListening(app));
        say(app, "hello send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Hello there", 4000);
        QCOMPARE(field(app, "phase"), "idle");
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Hello there");
        QVERIFY(!app.desktop().deliveries.first().pressReturn);
        QVERIFY(field(app, "outputWarning").contains("did not end with it"));
        QVERIFY(app.desktop().copied.isEmpty());

        QVERIFY(enableVoiceSend(app, {{"voiceSendAutoStop", false}}));
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Done, send"); };
        QVERIFY(untilListening(app));
        say(app, "hello send");
        QTest::qWait(150);
        QCOMPARE(field(app, "phase"), "listening");
        QVERIFY(app.desktop().deliveries.isEmpty());
        QVERIFY(app.call("stop"));
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Done", 4000);
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Done");
        QVERIFY(app.desktop().deliveries.first().pressReturn);

        QVERIFY(enableVoiceSend(app, {{"voiceSendAutoStop", true}}));
        app.desktop().window->appId = "kitty";
        app.desktop().window->title = "shell";
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Term, send"); };
        QVERIFY(untilListening(app));
        say(app, "term send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Term", 4000);
        QCOMPARE(field(app, "phase"), "idle");
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Term");
        QVERIFY(!app.desktop().deliveries.first().pressReturn);
        QVERIFY(field(app, "outputWarning").contains("terminal"));

        QVERIFY(enableVoiceSend(app, {{"voiceSendAllowTerminals", true}}));
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Term2, send"); };
        QVERIFY(untilListening(app));
        say(app, "term2 send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Term2", 4000);
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Term2");
        QVERIFY(app.desktop().deliveries.first().pressReturn);
        QVERIFY(field(app, "outputWarning").isEmpty());

        QVERIFY(enableVoiceSend(app, {{"voiceSendAllowTerminals", false}}));
        app.desktop().window->appId = "firefox";
        app.desktop().window->title = "Chat";
        app.desktop().focus = Kivi::SensitiveFocus::Unknown;
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Unknown, send"); };
        QVERIFY(untilListening(app));
        say(app, "unknown send");
        QTest::qWait(150);
        QCOMPARE(field(app, "phase"), "listening");
        QVERIFY(app.desktop().deliveries.isEmpty());
        QVERIFY(app.call("stop"));
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Unknown, send", 4000);
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Unknown, send");
        QVERIFY(!app.desktop().deliveries.first().pressReturn);

        QVERIFY(enableVoiceSend(app, {{"voiceSendAllowUnverifiedFocus", true}}));
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Unknown2, send"); };
        QVERIFY(untilListening(app));
        say(app, "unknown2 send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Unknown2", 4000);
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "Unknown2");
        QVERIFY(app.desktop().deliveries.first().pressReturn);
        app.desktop().focus = Kivi::SensitiveFocus::Clear;

        const int historyBeforeTriggerOnly = app.history().size();
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("send"); };
        QVERIFY(untilListening(app));
        say(app, "hello send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "phase"), "idle", 4000);
        QCOMPARE(app.desktop().deliveries.size(), 1);
        QCOMPARE(app.desktop().deliveries.first().text, "");
        QVERIFY(app.desktop().deliveries.first().pressReturn);
        QCOMPARE(field(app, "lastText"), "");
        QCOMPARE(app.history().size(), historyBeforeTriggerOnly);

        QVERIFY(enableVoiceSend(app, {{"voiceSendPressEnter", false}, {"voiceSendAllowUnverifiedFocus", true}}));
        app.desktop().deliveries.clear();
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("send"); };
        QVERIFY(untilListening(app));
        say(app, "hello send");
        QTRY_VERIFY_WITH_TIMEOUT(!field(app, "outputWarning").isEmpty(), 4000);
        QCOMPARE(field(app, "phase"), "idle");
        QVERIFY(app.desktop().deliveries.isEmpty());
        QCOMPARE(field(app, "lastText"), "");
        QCOMPARE(app.history().size(), historyBeforeTriggerOnly);

        QVERIFY(enableVoiceSend(app, {{"voiceSendPressEnter", true}, {"voiceSendAutoStop", true}}));
        app.desktop().focus = Kivi::SensitiveFocus::Clear;
        app.desktop().deliveries.clear();
        app.service.finalFor = nullptr;
        QVERIFY(untilListening(app));
        say(app, "held send");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "phase"), "finishing", 4000);
        QVERIFY(app.call("cancel"));
        QTest::qWait(150);
        QVERIFY(app.desktop().deliveries.isEmpty());
        QCOMPARE(field(app, "phase"), "idle");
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
        QVERIFY(!app.state().value("signedIn").toBool());
        QCOMPARE(field(app, "lastText"), "");
        QCOMPARE(field(app, "lastRaw"), "");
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
        privacy = completedDeletion("receipt-1", 120);
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.history().isEmpty());
        QCOMPARE(field(app, "lastText"), "");
        QCOMPARE(field(app, "lastRaw"), "");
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
            return heldPreview("Deleted words");
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Deleted words", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(fromRecording));
        QVERIFY(app.dictate());
        const QString takeId = field(app, "lastTakeId");
        app.service.finalFor = nullptr;
        app.service.sawContext = false;
        QVERIFY(app.call("take_retry", {{"takeId", takeId}}));
        if (fromRecording) {
            QTRY_VERIFY_WITH_TIMEOUT(app.service.sawContext, 4000);
            say(app, "Deleted words");
            QTRY_COMPARE_WITH_TIMEOUT(field(app, "partial"), "Deleted words", 4000);
        } else {
            QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        }
        privacy = completedDeletion("receipt-4", 120);
        QVERIFY(app.call("privacy_get"));
        QVERIFY(!flag(app, "retrying"));
        QCOMPARE(field(app, "phase"), "idle");
        QCOMPARE(field(app, "partial"), "");
        if (fromRecording && app.service.client)
            app.service.client->sendTextMessage(QString::fromUtf8(compactJson(finalMessage("Deleted words"))));
        app.sarvam.release();
        QTest::qWait(500);
        QVERIFY2(app.history().isEmpty(), "the retry put the deleted take back in history");
        QCOMPARE(field(app, "lastText"), "");
        QCOMPARE(field(app, "lastTakeId"), "");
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
            return heldPreview("Delete me");
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Delete me", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(fromRecording));
        QVERIFY(app.dictate());
        const QString takeId = field(app, "lastTakeId");
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"autoPaste", true}}}}));
        app.service.finalFor = nullptr;
        app.service.sawContext = false;
        app.desktop().deliveries.clear();
        QVERIFY(app.call("take_retry", {{"takeId", takeId}}));
        if (fromRecording)
            QTRY_VERIFY_WITH_TIMEOUT(app.service.client && app.service.sawContext, 4000);
        else
            QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        QVERIFY(app.call(command, {{"takeId", takeId}}));
        QVERIFY(app.history().isEmpty());
        QVERIFY(!flag(app, "retrying"));
        QCOMPARE(field(app, "phase"), "idle");
        if (fromRecording && app.service.client)
            app.service.client->sendTextMessage(QString::fromUtf8(compactJson(finalMessage("Delete me"))));
        app.sarvam.release();
        QTest::qWait(500);
        QVERIFY2(app.history().isEmpty(), "the finished retry put the deleted take back in history");
        QVERIFY2(app.desktop().deliveries.isEmpty(), "a deleted retry was pasted");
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
            return heldPreview("Polished");
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Older take", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        const QString older = field(app, "lastTakeId");
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Newer take", true); };
        QVERIFY(app.dictate());
        const QString newer = field(app, "lastTakeId");
        QVERIFY(app.call("take_retry_all"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), 1, 4000);
        QVERIFY(app.call("history_delete", {{"takeId", deleteRunning ? newer : older}}));
        const int requests = deleteRunning ? 2 : 1;
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/format-preview"), requests, 4000);
        app.sarvam.release();
        QTRY_VERIFY_WITH_TIMEOUT(!flag(app, "retrying"), 4000);
        QCOMPARE(app.history().size(), 1);
        QCOMPARE(app.history().at(0).toObject().value("id").toString(), deleteRunning ? older : newer);
        QCOMPARE(app.history().at(0).toObject().value("status").toString(), "complete");
        QCOMPARE(field(app, "error"), "");
    }

    void deletedRetryLeavesTheNextSignInAlone() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", 0));
        bool holdTokens = false;
        int held = 0;
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (holdTokens && request.path == "/api/v2/auth/jwt") {
                ++held;
                return claimedJwt(request, 0, true);
            }
            return claimedJwt(request, 0);
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Older take", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        const QString older = field(app, "lastTakeId");
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Newer take", true); };
        QVERIFY(app.dictate());
        const QString newer = field(app, "lastTakeId");
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Polished"); };
        holdTokens = true;
        QVERIFY(app.call("take_retry_all"));
        QTRY_VERIFY_WITH_TIMEOUT(held >= 1, 4000);
        QVERIFY(app.call("history_delete", {{"takeId", newer}}));
        holdTokens = false;
        app.sarvam.release();
        QTRY_COMPARE_WITH_TIMEOUT(app.history().at(0).toObject().value("status").toString(), "complete", 4000);
        QCOMPARE(app.history().size(), 1);
        QCOMPARE(app.history().at(0).toObject().value("id").toString(), older);
        QCOMPARE(field(app, "error"), "");
    }

    void retryUsesResolvedStylePreset_data() {
        QTest::addColumn<bool>("fromRecording");
        QTest::addColumn<QString>("resolved");
        QTest::addColumn<QString>("settingAtTake");
        QTest::addColumn<QString>("settingAtRetry");
        QTest::addColumn<QString>("expected");
        for (const bool recording : {false, true}) {
            const QByteArray from = recording ? "from recording, " : "from text, ";
            QTest::newRow(from + "resolved by server") << recording << "formal" << "casual" << "casual" << "formal";
            QTest::newRow(from + "none sent") << recording << "" << "formal" << "formal" << "formal";
            QTest::newRow(from + "none sent, setting chosen later") << recording << "" << "" << "formal" << "formal";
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
        const QString takeId = field(app, "lastTakeId");
        QVERIFY(app.call("settings_set", {{"settings", QJsonObject{{"stylePreset", settingAtRetry}}}}));
        QString replayPreset;
        app.service.finalFor = [&](const QJsonObject &endOfSpeech) {
            replayPreset = endOfSpeech.value("general_app_style_preset").toString();
            QJsonObject message = finalMessage("Hello world");
            message.remove("resolved_preset");
            return message;
        };
        QVERIFY(app.call("take_retry", {{"takeId", takeId}}));
        if (fromRecording)
            QTRY_COMPARE_WITH_TIMEOUT(replayPreset, expected, 4000);
        else {
            QTRY_VERIFY_WITH_TIMEOUT(!previewBody.isEmpty(), 4000);
            QCOMPARE(QJsonDocument::fromJson(previewBody).object().value("base_preset").toString(), expected);
        }
        QTRY_COMPARE_WITH_TIMEOUT(app.history().at(0).toObject().value("status").toString(), "complete", 4000);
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
        const QString takeId = field(app, "lastTakeId");
        privacy = completedDeletion("receipt-7", -60);
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(field(app, "lastText"), "Newer words");
        QCOMPARE(field(app, "lastTakeId"), takeId);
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
        app.capture.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        privacy = completedDeletion("receipt-5", 0);
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(field(app, "lastText"), "");
        QVERIFY(app.call("stop"));
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "lastText"), "Later words", 4000);
        QCOMPARE(app.history().size(), 1);
        QCOMPARE(app.history().first().toObject().value("id").toString(), field(app, "lastTakeId"));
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
        privacy = completedDeletion("receipt-6", 120, org, deletedWorkspace);
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(field(app, "lastText"), remaining);
    }

    void dictationStartReportsRefusal() {
        DaemonHarness app;
        QVERIFY(app.start());
        for (const QString &command : {QStringLiteral("start"), QStringLiteral("toggle")}) {
            QJsonObject response;
            QVERIFY2(!app.call(command, {}, &response), qPrintable(command + " reported success while signed out"));
            QCOMPARE(response.value("error").toString(), "Sign in with your Sarvam account first.");
        }
    }

    void startAndToggleEndAnEdit() {
        DaemonHarness authorizing;
        QVERIFY(writeDemoSession(authorizing.dir.path() + "/data", "org-1", "workspace-1", -60));
        authorizing.sarvam.respond = slowJwtMint;
        QVERIFY(authorizing.start());
        QVERIFY(authorizing.quietSettings(false));
        for (const QString &command : {QStringLiteral("start"), QStringLiteral("toggle")}) {
            QVERIFY(authorizing.call("edit_start"));
            QCOMPARE(field(authorizing, "phase"), "connecting");
            QVERIFY2(!authorizing.capture.started, "the edit left authorizing before the command");
            QJsonObject response;
            QVERIFY2(authorizing.call(command, {}, &response), qPrintable(command + " was refused"));
            QCOMPARE(response.value("error").toString(), "");
            QCOMPARE(field(authorizing, "phase"), "idle");
            QTest::qWait(900);
            QCOMPARE(field(authorizing, "phase"), "idle");
            QVERIFY2(!authorizing.capture.started, "the discarded edit's token started the microphone");
        }

        DaemonHarness listening;
        QVERIFY(writeDemoSession(listening.dir.path() + "/data"));
        listening.service.finalFor = nullptr;
        QVERIFY(listening.start());
        QVERIFY(listening.quietSettings(false));
        for (const QString &command : {QStringLiteral("start"), QStringLiteral("toggle")}) {
            listening.service.sawContext = false;
            QVERIFY(listening.call("edit_start"));
            QTRY_COMPARE_WITH_TIMEOUT(field(listening, "phase"), "listening", 4000);
            QVERIFY(listening.call(command));
            QCOMPARE(field(listening, "phase"), "finishing");
            QVERIFY(listening.call("cancel"));
            QCOMPARE(field(listening, "phase"), "idle");
        }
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
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.call(command));
        QCOMPARE(field(app, "phase"), "connecting");
        QVERIFY(app.call(command));
        QTest::qWait(900);
        QVERIFY2(!app.capture.started, "the second press started the microphone instead of stopping");
        QCOMPARE(field(app, "phase"), "idle");
    }

    void toggleDuringRetryStartsDictation() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = [](const FakeSarvam::Request &request) { return claimedJwt(request); };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Try again", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        app.capture.started = false;
        QVERIFY(app.call("take_retry", {{"takeId", field(app, "lastTakeId")}}));
        QCOMPARE(field(app, "phase"), "connecting");
        QVERIFY(app.call("toggle"));
        QTRY_VERIFY_WITH_TIMEOUT(app.capture.started, 4000);
        QVERIFY(app.call("cancel"));
    }

    void editToggleKeepsPendingEditDuringRetry() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", "org-1", "workspace-1", -60));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/edit")
                return FakeSarvam::Response{200, compactJson({{"text", "Edited words"}}), 0, true};
            return claimedJwt(request);
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Try again", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        const QString takeId = field(app, "lastTakeId");
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Make it shorter"); };
        app.service.sawContext = false;
        QVERIFY(app.call("edit_start"));
        QTRY_VERIFY_WITH_TIMEOUT(app.service.client && app.service.sawContext, 4000);
        app.capture.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        QVERIFY(app.call("edit_stop"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.count("/v1/edit"), 1, 4000);
        QCOMPARE(field(app, "phase"), "finishing");
        QVERIFY(app.call("take_retry", {{"takeId", takeId}}));
        QVERIFY(flag(app, "retrying"));
        QVERIFY(app.call("edit_toggle"));
        QCOMPARE(field(app, "phase"), "finishing");
        QVERIFY(!QJsonDocument(app.history()).toJson().contains("Edited words"));
        app.service.sawContext = false;
        app.desktop().deliveries.clear();
        app.sarvam.release();
        QTRY_VERIFY_WITH_TIMEOUT(QJsonDocument(app.history()).toJson().contains("Edited words"), 4000);
        QVERIFY2(!app.service.sawContext, "the retry reached the service before the edit finished");
        QTRY_COMPARE_WITH_TIMEOUT(app.desktop().deliveries.size(), 1, 4000);
        QCOMPARE(app.desktop().deliveries.first().text, "Edited words");
        QTRY_COMPARE_WITH_TIMEOUT(field(app, "phase"), "connecting", 4000);
        QVERIFY(flag(app, "retrying"));
        app.capture.started = false;
        QVERIFY(app.call("start"));
        QTRY_VERIFY_WITH_TIMEOUT(app.capture.started, 4000);
        QVERIFY(app.call("cancel"));
        QCOMPARE(app.desktop().deliveries.size(), 1);
    }
};

QTEST_MAIN(TakeFlowTests)
#include "take_flow_tests.moc"
