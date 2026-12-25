// Takes, retries and deletions through a running service.

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtTest>

#include "ipc/control.h"
#include "service/daemon.h"
#include "take/dictation.h"
#include "take/protocol.h"

#include "support/atspi.h"
#include "support/fake_desktop.h"
#include "support/fake_servers.h"
#include "support/files.h"
#include "support/harness.h"

using namespace support;

class TakeFlowTests : public QObject {
    Q_OBJECT

private slots:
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
};

QTEST_MAIN(TakeFlowTests)
#include "take_flow_tests.moc"
