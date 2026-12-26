// One take against the fake dictation service, and what goes over the wire.
// The long versions of these cases live in take_wire_tests and take_dictation_tests.
// Each name here still checks the same behaviour.

#include "audio/audio.h"
#include "core/client.h"
#include "core/endpoints.h"
#include "core/timings.h"
#include "core/trigger.h"
#include "store/settings.h"
#include "support/fake_servers.h"
#include "take/dictation_session.h"
#include "take/edit_request.h"
#include "take/voice_send.h"
#include "take/wire.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QTimeZone>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtEndian>
#include <QtTest>

using namespace kivi::take;
using support::FakeJsonServer;

namespace {

const QUuid kTakeId = QUuid::fromString(u"12345678-1234-5678-9abc-def012345678");

class Mic : public AudioCapture {
public:
    using AudioCapture::AudioCapture;
    void start(const QString &) override { running = true; }
    void stop() override { running = false; }
    void feed(int frames, char value = 'a') { emit chunk(QByteArray(frames * kFrameBytes, value)); }
    bool running = false;
};

// Acknowledges, confirms the audio and answers, unless the test steps in.
class Ear : public QObject {
public:
    Ear() : server("dictation", QWebSocketServer::NonSecureMode) {
        server.listen(QHostAddress::LocalHost, 0);
        connect(&server, &QWebSocketServer::newConnection, &server, [this] { onConnection(); });
    }

    QString url() const { return QString("ws://127.0.0.1:%1/v1/dictate/stream").arg(server.serverPort()); }

    void send(QWebSocket *socket, const QJsonObject &message) const {
        if (socket)
            socket->sendTextMessage(QString::fromUtf8(support::compactJson(message)));
    }

    int count(const QString &type) const {
        return static_cast<int>(std::count_if(messages.begin(), messages.end(), [&](const QJsonObject &message) {
            return message.value("type").toString() == type;
        }));
    }

    void confirm(QWebSocket *socket, const QJsonObject &endOfSpeech) const {
        const QJsonObject manifest = endOfSpeech.value("audio_manifest").toObject();
        send(socket, {{"type", "audio_complete"},
                      {"socket_generation", manifest.value("socket_generation")},
                      {"frame_count", manifest.value("frame_count")},
                      {"pcm_sha256", manifest.value("pcm_sha256")}});
    }

    QWebSocketServer server;
    QString sessionId = "session-1";
    QList<QWebSocket *> sockets;
    QNetworkRequest request;
    QJsonObject context;
    QList<QJsonObject> messages;
    QByteArray pcm;
    QString finalText = "Hello world";
    bool answer = true;
    std::function<bool(QWebSocket *, const QJsonObject &)> onText;
    std::function<bool(QWebSocket *, const QByteArray &)> onPacket;

private:
    void onConnection() {
        QWebSocket *socket = server.nextPendingConnection();
        socket->setParent(&server);
        sockets.append(socket);
        request = socket->request();
        send(socket, {{"type", "ack"}, {"session_id", sessionId}, {"audio_protocols", QJsonArray{"addressed_pcm_v1"}}});
        connect(socket, &QWebSocket::textMessageReceived, &server, [this, socket](const QString &text) {
            const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
            messages.append(message);
            if (message.value("type").toString() == "context")
                context = message;
            if (onText && onText(socket, message))
                return;
            const QString type = message.value("type").toString();
            if (type == "context") {
                send(socket, {{"type", "ready"},
                              {"audio_protocol", "addressed_pcm_v1"},
                              {"socket_generation", message.value("socket_generation")},
                              {"replay_from_sequence", 0}});
            } else if (type == "end_of_speech" && answer) {
                confirm(socket, message);
                send(socket, support::finalMessage(finalText));
            }
        });
        connect(socket, &QWebSocket::binaryMessageReceived, &server, [this, socket](const QByteArray &packet) {
            if (onPacket && onPacket(socket, packet))
                return;
            pcm.append(packet.mid(34));
        });
    }
};

class Take {
public:
    Take() {
        endpoints.dictation = ear.url();
        endpoints.rest = rest.url().toString();
        for (int &pause : timings.dictation.reconnect)
            pause = 5;
        auto &wait = timings.dictation;
        wait.lateFinalPoll = wait.lateFinalPollMin = 5;
        wait.lateFinalPollMax = 20;
        config.bearer = "test-token";
        config.refreshBearer = [](QObject *, BearerCallback done) { done(true, "test-token", {}); };
    }

    void open(std::unique_ptr<AudioCapture> capture) {
        session = std::make_unique<DictationSession>(config, endpoints, timings, std::move(capture));
        QObject::connect(session.get(), &Session::completed, session.get(), [this](const Transcript &transcript) {
            ++ends;
            text = transcript;
        });
        QObject::connect(session.get(), &Session::failed, session.get(), [this](const Failure &why) {
            ++ends;
            failure = why.code;
        });
        session->start();
    }

    void start() {
        auto capture = std::make_unique<Mic>();
        mic = capture.get();
        open(std::move(capture));
    }

    void finish() {
        session->stopCapture();
        session->finish({});
    }

    bool ended() { return QTest::qWaitFor([this] { return ends > 0; }, 5000); }

    Ear ear;
    FakeJsonServer rest;
    Kivi::Endpoints endpoints;
    Kivi::Timings timings;
    SessionConfig config;
    Mic *mic = nullptr;
    std::unique_ptr<DictationSession> session;
    Transcript text;
    QString failure;
    int ends = 0;
};

VoiceSendTarget chatWindow() {
    VoiceSendTarget target;
    target.valid = target.hasId = target.hasPid = target.hasTitle = target.hasApp = true;
    return target;
}

} // namespace

class TakeSessionTests : public QObject {
    Q_OBJECT

private slots:
    void addressedTakeFramesAndManifest() {
        QCOMPARE(idText(kTakeId), "12345678-1234-5678-9abc-def012345678");
        TakeAudio audio;
        const FrameRange whole = audio.append(QByteArray(700, 'a'));
        QCOMPARE(whole.first, 0);
        QCOMPARE(whole.count, 1);
        QCOMPARE(audio.pcm(whole).size(), kFrameBytes);
        QCOMPARE(audio.frameCount(), 1);

        const FrameRange rest = audio.finish();
        QVERIFY(audio.isFinished());
        QCOMPARE(rest.first, 1);
        QCOMPARE(rest.count, 1);
        QCOMPARE(audio.frameCount(), 2);
        const QByteArray padded = audio.pcm(rest);
        QCOMPARE(padded.left(60), QByteArray(60, 'a'));
        QCOMPARE(padded.mid(60), QByteArray(kFrameBytes - 60, '\0'));
        QCOMPARE(audio.sha256(), QCryptographicHash::hash(audio.pcm(), QCryptographicHash::Sha256).toHex());
        QCOMPARE(audio.manifest(3).value("socket_generation").toInt(), 3);
        QCOMPARE(audio.manifest(3).value("final_frame_sequence").toInt(), 1);
        QCOMPARE(audio.manifest(3).value("frame_count").toInt(), 2);
        QCOMPARE(audio.manifest(3).value("pcm_byte_count").toInt(), 1280);
        QCOMPARE(audio.manifest(3).value("sample_rate_hz").toInt(), 16000);
        QCOMPARE(audio.manifest(3).value("pcm_sha256").toString(), QString::fromLatin1(audio.sha256()));

        TakeAudio silent;
        QCOMPARE(silent.append({}).count, 0);
        QCOMPARE(silent.finish().first, 0);
        QCOMPARE(silent.pcm(), QByteArray(kFrameBytes, '\0'));
        QCOMPARE(silent.frameCount(), 1);
    }

    void kaf1Packets() {
        QByteArray pcm(300 * kFrameBytes, '\0');
        for (int frame = 0; frame < 300; ++frame)
            pcm[frame * kFrameBytes] = static_cast<char>(frame % 251);
        const QList<QByteArray> packets = audioPackets(kTakeId, 2, 7, pcm);
        QCOMPARE(packets.size(), 2);
        const auto check = [&](int index, int offset, int frames) {
            const QByteArray &packet = packets[index];
            QCOMPARE(packet.size(), 34 + frames * kFrameBytes);
            QCOMPARE(packet.left(4), "KAF1");
            QCOMPARE(packet.mid(4, 16), kTakeId.toRfc4122());
            QCOMPARE(qFromBigEndian<quint32>(packet.constData() + 20), quint32(2));
            QCOMPARE(qFromBigEndian<quint64>(packet.constData() + 24), quint64(7 + offset));
            QCOMPARE(qFromBigEndian<quint16>(packet.constData() + 32), quint16(frames));
            QCOMPARE(packet.mid(34), pcm.mid(offset * kFrameBytes, frames * kFrameBytes));
        };
        check(0, 0, 256);
        check(1, 256, 44);
        QVERIFY(audioPackets(kTakeId, 1, 0, QByteArray(1, 'x')).isEmpty());
    }

    void wireJson() {
        ContextInfo info;
        info.sessionId = "session-1";
        info.clientTakeId = "take-1";
        info.traceId = "0123456789abcdef0123456789abcdef";
        info.languageHint = "hi-IN";
        info.stylePreset = "casual";
        info.appName = "Slack";
        info.appClass = "slack";
        info.windowTitle = "#general";
        info.socketGeneration = 1;
        info.idleTimeoutSecs = 180;
        const QJsonObject context = contextMessage(info);
        QCOMPARE(context.value("type").toString(), "context");
        QCOMPARE(context.value("transcription_mode").toString(), "codemix");
        QCOMPARE(context.value("formatting_enabled").toBool(), true);
        QCOMPARE(context.value("audio_protocol").toString(), "addressed_pcm_v1");
        QCOMPARE(context.value("socket_generation").toInt(), 1);
        QCOMPARE(context.value("language_hint").toString(), "hi-IN");
        QCOMPARE(context.value("general_app_style_preset").toString(), "casual");
        QCOMPARE(context.value("app_context").toObject().value("app_name").toString(), "Slack");
        QCOMPARE(context.value("frontmost_app").toString(), "Slack");
        QVERIFY(context.value("traceparent").toString().startsWith("00-0123456789abcdef0123456789abcdef-"));
        info.formatting = false;
        QCOMPARE(contextMessage(info).value("formatting_enabled").toBool(), false);

        const QJsonObject end = endOfSpeechMessage("trace", "formal", "en-IN", {{"frame_count", 2}}, {});
        QCOMPARE(end.value("type").toString(), "end_of_speech");
        QCOMPARE(end.value("evidence_capture_enabled"), QJsonValue(false));
        QCOMPARE(end.value("audio_manifest").toObject().value("frame_count").toInt(), 2);

        const ServerMessage ack = parseServerMessage(
            {{"type", "ack"}, {"session_id", "srv"}, {"audio_protocols", QJsonArray{"addressed_pcm_v1"}}});
        QCOMPARE(ack.kind, ServerMessage::Kind::Ack);
        QVERIFY(ack.audioProtocols.contains("addressed_pcm_v1"));
        const ServerMessage ready = parseServerMessage(
            {{"type", "ready"}, {"audio_protocol", "addressed_pcm_v1"}, {"socket_generation", 1}});
        QCOMPARE(ready.kind, ServerMessage::Kind::Ready);
        QCOMPARE(ready.socketGeneration, quint32(1));
        const ServerMessage complete =
            parseServerMessage({{"type", "audio_complete"}, {"frame_count", 4}, {"pcm_sha256", "abc"}});
        QCOMPARE(complete.kind, ServerMessage::Kind::AudioComplete);
        QCOMPARE(complete.frameCount, 4);
        QCOMPARE(complete.pcmSha256, "abc");
        const ServerMessage final = parseServerMessage({{"type", "final"},
                                                         {"formatted_text", "Hello."},
                                                         {"raw_transcript", "hello"},
                                                         {"resolved_persona", "work"},
                                                         {"resolved_preset", "casual"}});
        QCOMPARE(final.kind, ServerMessage::Kind::Final);
        QCOMPARE(final.formattedText, "Hello.");
        QCOMPARE(final.rawTranscript, "hello");
        QCOMPARE(final.resolvedPersona, "work");
        QCOMPARE(final.resolvedPreset, "casual");
        const ServerMessage interim = parseServerMessage({{"type", "interim"}, {"text", "hel"}});
        QCOMPARE(interim.kind, ServerMessage::Kind::Interim);
        QCOMPARE(interim.text, "hel");
        const ServerMessage error = parseServerMessage({{"type", "error"}, {"code", "BAD"}, {"message", "no"}});
        QCOMPARE(error.kind, ServerMessage::Kind::Error);
        QCOMPARE(error.errorCode, "BAD");
    }

    void voiceSendTriggerMatching() {
        QCOMPARE(Kivi::normalizeVoiceSendTrigger("  Send   now! "), "Send now");
        QVERIFY(Kivi::isValidVoiceSendTrigger("send"));
        QVERIFY(Kivi::isValidVoiceSendTrigger("send now"));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QString("भेजो")));
        QVERIFY(!Kivi::isValidVoiceSendTrigger({}));
        QVERIFY(!Kivi::isValidVoiceSendTrigger("!!!"));
        QVERIFY(Kivi::isValidVoiceSendTrigger(QString(64, 'a')));
        QVERIFY(!Kivi::isValidVoiceSendTrigger(QString(65, 'a')));

        const auto matched = [](const char *text, const char *trigger, const char *left) {
            const VoiceSendMatch result = stripVoiceSendTrigger(text, trigger);
            QVERIFY2(result.matched, text);
            QCOMPARE(result.text, left);
        };
        matched("hello, hello, hello, send", "send", "hello, hello, hello");
        matched("Hello, hello, hello, send.", "send", "Hello, hello, hello");
        matched("hello send", "send", "hello");
        matched("hello. send", "send", "hello.");
        matched("hello; send", "send", "hello");
        matched("send", "send", "");
        matched("SEND!", "send", "");
        matched("send send", "send", "send");
        matched("hello, send now.", "send now", "hello");
        matched("hello, send   now", "send now", "hello");
        matched("नमस्ते, भेजो!", "भेजो", "नमस्ते");
        matched("hello CAFÉ", "café", "hello");
        for (const char *text : {"resend", "sender", "please send this", "hello send now", "object.send",
                                 "example.com/send", "hello,send"})
            QVERIFY2(!stripVoiceSendTrigger(text, "send").matched, text);

        VoiceSendSettings settings;
        settings.enabled = true;
        settings.autoPaste = true;
        VoiceSendTarget target = chatWindow();
        QVERIFY(voiceSendEligible(settings, target));
        settings.autoPaste = false;
        QVERIFY(!voiceSendEligible(settings, target));
        settings.autoPaste = true;
        target.valid = false;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.hasId = false;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.hasPid = false;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.hasTitle = false;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.hasApp = false;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.self = true;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.sensitive = true;
        QVERIFY(!voiceSendEligible(settings, target));
        target = chatWindow();
        target.sensitiveUnverified = true;
        QVERIFY(!voiceSendEligible(settings, target));
        settings.allowUnverifiedFocus = true;
        QVERIFY(voiceSendEligible(settings, target));
        settings.allowUnverifiedFocus = false;
        target.sensitiveUnverified = false;
        target.terminal = true;
        QVERIFY(voiceSendEligible(settings, target));
        settings.enabled = false;
        QVERIFY(!voiceSendEligible(settings, target));

        Settings now;
        now.voiceSendEnabled = true;
        now.autoPaste = true;
        now.voiceSendAutoStop = true;
        now.voiceSendTrigger = "send";
        VoiceSend armed(now, chatWindow());
        armed.focusChecked(false, false);
        QVERIFY(armed.shouldStop("hello send", now));
        now.voiceSendAutoStop = false;
        VoiceSend manual(now, chatWindow());
        manual.focusChecked(false, false);
        QVERIFY(!manual.shouldStop("hello send", now));
        now.voiceSendEnabled = false;
        QVERIFY(!armed.shouldStop("hello send", now));
        now.voiceSendEnabled = true;
        QVERIFY(!VoiceSend(now, chatWindow()).shouldStop("hello", now));

        const auto resolve = [](const QString &formatted, bool eligible, bool pressEnter, bool stopped,
                                bool allowTerminals = true, bool terminal = false) {
            return resolveVoiceSend(formatted, "send", eligible, pressEnter, allowTerminals, terminal, stopped);
        };
        VoiceSendDecision decision = resolve("hello, send", true, true, false);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, "hello");
        QVERIFY(decision.submit);
        QVERIFY(!decision.warning);
        QVERIFY(!decision.terminalWithheld);

        decision = resolve("hello", true, true, false);
        QVERIFY(!decision.matched);
        QVERIFY(!decision.warning);
        QCOMPARE(decision.text, "hello");

        decision = resolve("hello", true, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);

        decision = resolve("hello, send", false, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);
        QCOMPARE(decision.text, "hello, send");

        decision = resolve({}, true, true, true);
        QVERIFY(!decision.matched);
        QVERIFY(decision.warning);
        QVERIFY(decision.text.isEmpty());

        decision = resolve("send", true, true, false);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(decision.submit);
        QVERIFY(!decision.warning);

        decision = resolve("send", true, false, false);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(!decision.submit);
        QVERIFY(decision.emptyNoEnter);
        QVERIFY(decision.warning);

        decision = resolve("hello, send", true, false, false);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, "hello");
        QVERIFY(!decision.submit);
        QVERIFY(!decision.emptyNoEnter);
        QVERIFY(!decision.warning);

        decision = resolve("hello, send", true, true, false, false, true);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, "hello");
        QVERIFY(!decision.submit);
        QVERIFY(decision.terminalWithheld);
        QVERIFY(decision.warning);

        decision = resolve("hello, send", true, true, false, true, true);
        QVERIFY(decision.matched);
        QCOMPARE(decision.text, "hello");
        QVERIFY(decision.submit);
        QVERIFY(!decision.terminalWithheld);
        QVERIFY(!decision.warning);

        decision = resolve("send", true, true, false, false, true);
        QVERIFY(decision.matched);
        QVERIFY(decision.text.isEmpty());
        QVERIFY(!decision.submit);
        QVERIFY(decision.terminalWithheld);
        QVERIFY(decision.emptyNoEnter);
        QVERIFY(decision.warning);
    }

    void editRequestHelpers() {
        QCOMPARE(editRequest("Hello world", "make it formal", "org.gnome.TextEditor", "Text Editor"),
                 (QJsonObject{{"text", "Hello world"},
                              {"mode", "text_edit"},
                              {"persona_slug", "global"},
                              {"edit_request_text", "make it formal"},
                              {"app_bundle_id", "org.gnome.TextEditor"},
                              {"app_name", "Text Editor"}}));
        QVERIFY(!editRequest({}, {}, {}, {}).contains("formatting_enabled"));
        QCOMPARE(editedText({{"text", "Hello, world!"}}), "Hello, world!");
        QVERIFY(editedText({}).isEmpty());
    }

    void dictationWithUnknownWindowStillSendsAppContext() {
        Take take;
        take.start();
        QTRY_VERIFY(!take.ear.context.isEmpty());
        take.session->cancel("test");
        QCOMPARE(take.ear.context.value("app_context").toObject(),
                 (QJsonObject{{"app_name", "Kivi"}, {"bundle_id", "kivi"}}));
        QCOMPARE(take.ear.context.value("frontmost_app").toString(), "Kivi");
    }

    void dictationAgainstFakeServer() {
        Take take;
        take.ear.finalText = "Namaste, duniya!";
        take.ear.onText = [&](QWebSocket *socket, const QJsonObject &message) {
            if (message.value("type").toString() != "end_of_speech")
                return false;
            take.ear.confirm(socket, message);
            take.ear.send(socket, {{"type", "final"},
                                   {"formatted_text", "Namaste, duniya!"},
                                   {"raw_transcript", "namaste duniya"},
                                   {"resolved_persona", "personal"},
                                   {"resolved_preset", "casual"},
                                   {"formatting_degraded", false},
                                   {"output_suspect", false}});
            return true;
        };
        take.config.languageHint = "hi-IN";
        take.config.stylePreset = "casual";
        take.config.appName = "Test App";
        take.config.appClass = "test-app";
        take.config.windowTitle = "Test Window";
        take.start();
        QVERIFY(take.mic->running);
        emit take.mic->chunk(QByteArray(1500, 'a'));
        emit take.mic->chunk(QByteArray(500, 'b'));
        take.finish();
        QVERIFY(!take.mic->running);
        QVERIFY2(take.ended(), qPrintable(take.failure));
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Namaste, duniya!");
        QCOMPARE(take.text.raw, "namaste duniya");
        QCOMPARE(take.text.resolvedPreset, "casual");
        QCOMPARE(take.ear.context.value("socket_generation").toInt(), 1);
        QCOMPARE(take.ear.pcm.size(), 4 * kFrameBytes);
        const QJsonObject manifest = take.ear.messages.last().value("audio_manifest").toObject();
        QCOMPARE(manifest.value("frame_count").toInt(), 4);
        QCOMPARE(manifest.value("pcm_sha256").toString().toLatin1(),
                 QCryptographicHash::hash(take.ear.pcm, QCryptographicHash::Sha256).toHex());
        const QNetworkRequest &request = take.ear.request;
        QCOMPARE(request.rawHeader("Authorization"), "Bearer test-token");
        QCOMPARE(request.rawHeader("X-Client-Platform"), Kivi::kClientPlatform);
        QCOMPARE(request.rawHeader("X-Client-Version"), Kivi::kClientVersion);
        QCOMPARE(request.rawHeader("X-Client-Build"), Kivi::kClientBuild);
        QCOMPARE(request.rawHeader("X-Client-Timezone"), QTimeZone::systemTimeZoneId());
        QCOMPARE(request.rawHeader("User-Agent"), "Kivi/1.9.9");
    }

    void protocolSuspectFlagsAndReplayChunks() {
        const ServerMessage degraded = parseServerMessage(
            {{"type", "final"},
             {"formatted_text", "ok"},
             {"raw_transcript", "raw"},
             {"metadata", QJsonObject{{"raw_ladder_exhausted", true}, {"client_take_id", "take-1"}}},
             {"raw_segments", QJsonArray{"raw", "parts"}}});
        QVERIFY(degraded.formattingDegraded);
        QVERIFY(degraded.outputSuspect);
        QVERIFY(!degraded.declaredClean);
        QVERIFY(!declaredClean(QJsonObject{{"type", "final"}}));
        QCOMPARE(degraded.clientTakeId, "take-1");
        QCOMPARE(degraded.rawSegments.join(' '), "raw parts");

        const QJsonObject clean{{"type", "final"}, {"formatting_degraded", false}, {"output_suspect", false}};
        QVERIFY(parseServerMessage(clean).declaredClean);
        QVERIFY(declaredClean(clean));
        QVERIFY(!parseServerMessage({{"type", "final"}, {"formatted_text", "ok"}}).declaredClean);
        QVERIFY(parseServerMessage({{"type", "final"}, {"formatting_degraded_slices", 2.0}}).formattingDegraded);
        QVERIFY(parseServerMessage({{"type", "final"}, {"formatting_meta", QJsonObject{{"output_suspect", true}}}})
                    .outputSuspect);

        TakeAudio audio;
        audio.append(QByteArray(kFrameBytes, 'a'));
        audio.append(QByteArray(100, 'b'));
        audio.finish();
        QCOMPARE(audio.pcm().size(), 2 * kFrameBytes);
        const QByteArray replay = audio.pcm({1, 1});
        QCOMPARE(replay.size(), kFrameBytes);
        QCOMPARE(replay.left(100), QByteArray(100, 'b'));
    }

    void dictationReplayAndSuspectFinal() {
        Take take;
        take.ear.onText = [&](QWebSocket *socket, const QJsonObject &message) {
            if (message.value("type").toString() != "end_of_speech")
                return false;
            take.ear.confirm(socket, message);
            take.ear.send(socket, {{"type", "final"},
                                   {"formatted_text", "polished"},
                                   {"raw_transcript", "raw"},
                                   {"formatting_degraded", true},
                                   {"output_suspect", true}});
            return true;
        };
        take.config.takeId = "12345678-1234-5678-9abc-def012345678";
        take.config.replay = Replay{QByteArray(2 * kFrameBytes, 'z')};
        auto capture = std::make_unique<Mic>();
        take.mic = capture.get();
        take.open(std::move(capture));
        QVERIFY2(take.ended(), qPrintable(take.failure));
        QCOMPARE(take.failure, "");
        QVERIFY(!take.mic->running);
        QCOMPARE(take.ear.context.value("client_take_id").toString(), take.config.takeId);
        QCOMPARE(take.ear.pcm, take.config.replay->pcm);
        QCOMPARE(take.text.formatted, "polished");
        QCOMPARE(take.text.raw, "raw");
        QVERIFY(take.text.outputSuspect);
        QVERIFY(take.text.formattingDegraded);
    }

    void dictationReconnectsAndReplays() {
        Take take;
        take.ear.onPacket = [&](QWebSocket *socket, const QByteArray &) {
            if (take.ear.sockets.size() > 1)
                return false;
            socket->abort();
            return true;
        };
        take.start();
        take.mic->feed(2, 'a');
        QTRY_COMPARE(take.ear.sockets.size(), 2);
        take.mic->feed(1, 'b');
        QTRY_COMPARE(take.ear.pcm.size(), 3 * kFrameBytes);
        take.finish();
        QVERIFY2(take.ended(), qPrintable(take.failure));
        QCOMPARE(take.failure, "");
        QCOMPARE(take.ear.pcm, QByteArray(2 * kFrameBytes, 'a') + QByteArray(kFrameBytes, 'b'));
        QCOMPARE(take.ear.messages.last().value("audio_manifest").toObject().value("socket_generation").toInt(), 2);
    }

    void dictationRepairsMissingRange() {
        Take take;
        take.ear.onText = [&](QWebSocket *socket, const QJsonObject &message) {
            if (message.value("type").toString() != "end_of_speech" || take.ear.count("end_of_speech") > 1)
                return false;
            take.ear.pcm.clear();
            take.ear.send(socket, {{"type", "audio_incomplete"},
                                   {"socket_generation", 1},
                                   {"missing_ranges", QJsonArray{QJsonObject{{"first", 1}, {"last", 1}}}}});
            return true;
        };
        take.start();
        take.mic->feed(2, 'r');
        take.finish();
        QVERIFY2(take.ended(), qPrintable(take.failure));
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Hello world");
        QCOMPARE(take.ear.count("end_of_speech"), 2);
        QCOMPARE(take.ear.pcm.size(), kFrameBytes);
    }

    void dictationLateFinalRecovery() {
        Take take;
        take.ear.sessionId = "sess-late";
        take.ear.onText = [&](QWebSocket *socket, const QJsonObject &message) {
            if (message.value("type").toString() != "end_of_speech")
                return false;
            take.ear.confirm(socket, message);
            socket->close();
            return true;
        };
        int polls = 0;
        take.rest.respond = [&](const FakeJsonServer::Request &) {
            if (++polls == 1)
                return FakeJsonServer::Response{200, R"({"state":"in_progress","retry_after_ms":5})"};
            return FakeJsonServer::Response{
                200, support::compactJson({{"state", "completed"},
                                           {"session_id", "sess-late"},
                                           {"formatted_text", "recovered text"},
                                           {"raw_transcript", "recovered raw"},
                                           {"formatting_degraded", false},
                                           {"output_suspect", false}})};
        };
        take.start();
        take.mic->feed(1, 'c');
        take.finish();
        QVERIFY2(take.ended(), qPrintable(take.failure));
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "recovered text");
        QCOMPARE(take.text.raw, "recovered raw");
        QVERIFY(!take.text.outputSuspect);
        QVERIFY(!take.text.formattingDegraded);
        QVERIFY(polls >= 2);
        QCOMPARE(take.rest.requests.first().path, "/v1/sessions/sess-late/final");
        QCOMPARE(take.rest.requests.first().headers.value("authorization"), "Bearer test-token");
        QCOMPARE(take.rest.requests.first().headers.value("user-agent"), "Kivi/1.9.9");
    }
};

QTEST_MAIN(TakeSessionTests)
#include "take_session_tests.moc"
