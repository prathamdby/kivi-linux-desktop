// One take against the fake dictation service, and what goes over the wire.

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtEndian>
#include <QtTest>

#include "service/daemon.h"
#include "take/dictation.h"
#include "take/edit.h"
#include "take/protocol.h"
#include "take/voicetrigger.h"

#include "support/fake_servers.h"
#include "support/harness.h"

using namespace support;

class TakeSessionTests : public QObject {
    Q_OBJECT

private slots:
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
};

QTEST_MAIN(TakeSessionTests)
#include "take_session_tests.moc"
