// What goes over the dictation socket, the edit request, and voice send's rules.

#include "core/trigger.h"
#include "store/settings.h"
#include "take/edit_request.h"
#include "take/voice_send.h"
#include "take/wire.h"

#include <QJsonArray>
#include <QtEndian>
#include <QtTest>

using namespace kivi::take;

namespace {

const QUuid kTakeId = QUuid::fromString(u"12345678-1234-5678-9abc-def012345678");

VoiceSendTarget chatWindow() {
    VoiceSendTarget target;
    target.valid = target.hasId = target.hasPid = target.hasTitle = target.hasApp = true;
    return target;
}

} // namespace

class TakeWireTests : public QObject {
    Q_OBJECT

private slots:
    void audioFramesAndManifest() {
        QCOMPARE(idText(kTakeId), QString("12345678-1234-5678-9abc-def012345678"));
        TakeAudio audio;
        FrameRange whole = audio.append(QByteArray(700, 'a'));
        QCOMPARE(whole.first, 0);
        QCOMPARE(whole.count, 1);
        QCOMPARE(audio.frameCount(), 1);

        whole = audio.finish();
        QVERIFY(audio.isFinished());
        QCOMPARE(whole.first, 1);
        QCOMPARE(whole.count, 1);
        QCOMPARE(audio.frameCount(), 2);
        const QByteArray last = audio.pcm(whole);
        QCOMPARE(last.size(), kFrameBytes);
        QCOMPARE(last.left(60), QByteArray(60, 'a'));
        QCOMPARE(last.mid(60), QByteArray(kFrameBytes - 60, '\0'));
        QCOMPARE(audio.sha256(), QCryptographicHash::hash(audio.pcm(), QCryptographicHash::Sha256).toHex());

        QCOMPARE(audio.manifest(3), (QJsonObject{{"socket_generation", 3},
                                                 {"final_frame_sequence", 1},
                                                 {"frame_count", 2},
                                                 {"pcm_byte_count", 1280},
                                                 {"sample_rate_hz", 16000},
                                                 {"channels", 1},
                                                 {"bits_per_sample", 16},
                                                 {"pcm_sha256", QString::fromLatin1(audio.sha256())}}));
    }

    void silenceBecomesOneFrame() {
        TakeAudio audio;
        QCOMPARE(audio.append({}).count, 0);
        QCOMPARE(audio.finish().count, 1);
        QCOMPARE(audio.pcm(), QByteArray(kFrameBytes, '\0'));
    }

    void packets() {
        QByteArray pcm(300 * kFrameBytes, '\0');
        for (int frame = 0; frame < 300; ++frame)
            pcm[frame * kFrameBytes] = static_cast<char>(frame % 251);

        const QList<QByteArray> packets = audioPackets(kTakeId, 2, 7, pcm);
        QCOMPARE(packets.size(), 2);
        const auto check = [&](int index, int offset, int frames) {
            const QByteArray &packet = packets[index];
            QCOMPARE(packet.size(), 34 + frames * kFrameBytes);
            QCOMPARE(packet.left(4), QByteArray("KAF1"));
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

    void context() {
        ContextInfo info;
        info.sessionId = "session-1";
        info.clientTakeId = "take-1";
        info.traceId = "0123456789abcdef0123456789abcdef";
        info.languageHint = "hi-IN";
        info.stylePreset = "casual";
        info.appName = "Slack";
        info.appClass = "slack";
        info.windowTitle = "#general";
        info.idleTimeoutSecs = 180;
        QJsonObject message = contextMessage(info);
        QVERIFY(message.take("traceparent").toString().startsWith("00-0123456789abcdef0123456789abcdef-"));
        QCOMPARE(message, (QJsonObject{
                              {"type", "context"},
                              {"transcription_mode", "codemix"},
                              {"formatting_enabled", true},
                              {"session_id", "session-1"},
                              {"auto_persona_resolution", true},
                              {"client_capabilities",
                               QJsonObject{{"spoken_shortcuts_v1", true}, {"addressed_pcm_v1", true}}},
                              {"supports_formatting_progress", true},
                              {"incognito", false},
                              {"audio_protocol", "addressed_pcm_v1"},
                              {"socket_generation", 1},
                              {"language_hint", "hi-IN"},
                              {"client_take_id", "take-1"},
                              {"trace_id", info.traceId},
                              {"frontmost_app", "Slack"},
                              {"app_context", QJsonObject{{"app_name", "Slack"},
                                                          {"bundle_id", "slack"},
                                                          {"window_title", "#general"}}},
                              {"general_app_style_preset", "casual"},
                              {"idle_timeout_secs", 180},
                          }));
        info.formatting = false;
        info.incognito = true;
        message = contextMessage(info);
        QCOMPARE(message.value("formatting_enabled"), QJsonValue(false));
        QCOMPARE(message.value("incognito"), QJsonValue(true));
    }

    void unknownWindowIsSentAsKivi() {
        const QJsonObject message = contextMessage({});
        QCOMPARE(message.value("app_context").toObject(), (QJsonObject{{"app_name", "Kivi"}, {"bundle_id", "kivi"}}));
        QCOMPARE(message.value("frontmost_app").toString(), QString("Kivi"));
    }

    void endOfSpeech() {
        const QJsonObject message = endOfSpeechMessage("trace", "formal", "en-IN", {{"frame_count", 2}}, {});
        QCOMPARE(message.value("type").toString(), QString("end_of_speech"));
        QCOMPARE(message.value("evidence_capture_enabled"), QJsonValue(false));
        QCOMPARE(message.value("audio_manifest").toObject(), (QJsonObject{{"frame_count", 2}}));
        QCOMPARE(message.value("general_app_style_preset").toString(), QString("formal"));
        QCOMPARE(message.value("language_hint").toString(), QString("en-IN"));
        QCOMPARE(message.value("trace_id").toString(), QString("trace"));
    }

    void serverMessages() {
        using Message = ServerMessage;
        const Message ack = parseServerMessage(
            {{"type", "ack"}, {"session_id", "srv"}, {"audio_protocols", QJsonArray{"addressed_pcm_v1"}}});
        QCOMPARE(ack.kind, Message::Kind::Ack);
        QCOMPARE(ack.sessionId, QString("srv"));
        QCOMPARE(ack.audioProtocols, QStringList{"addressed_pcm_v1"});

        const Message ready = parseServerMessage({{"type", "ready"},
                                                  {"audio_protocol", "addressed_pcm_v1"},
                                                  {"socket_generation", 1},
                                                  {"replay_from_sequence", 0}});
        QCOMPARE(ready.kind, Message::Kind::Ready);
        QCOMPARE(ready.audioProtocol, QString("addressed_pcm_v1"));
        QCOMPARE(ready.socketGeneration, quint32(1));

        const Message complete = parseServerMessage(
            {{"type", "audio_complete"}, {"socket_generation", 1}, {"frame_count", 4}, {"pcm_sha256", "abc"}});
        QCOMPARE(complete.kind, Message::Kind::AudioComplete);
        QCOMPARE(complete.frameCount, 4);
        QCOMPARE(complete.pcmSha256, QString("abc"));

        const Message incomplete = parseServerMessage(
            {{"type", "audio_incomplete"}, {"missing_ranges", QJsonArray{QJsonObject{{"first", 1}, {"last", 3}}}}});
        QCOMPARE(incomplete.kind, Message::Kind::AudioIncomplete);
        QCOMPARE(incomplete.missing.size(), 1);
        QCOMPARE(incomplete.missing.first().first, 1);
        QCOMPARE(incomplete.missing.first().count, 3);

        const Message interim = parseServerMessage({{"type", "interim"}, {"text", "hel"}, {"segment_idx", 0}});
        QCOMPARE(interim.kind, Message::Kind::Interim);
        QCOMPARE(interim.text, QString("hel"));

        const Message error = parseServerMessage({{"type", "error"}, {"code", "BAD"}, {"message", "no"}});
        QCOMPARE(error.kind, Message::Kind::Error);
        QCOMPARE(error.errorCode, QString("BAD"));
        QCOMPARE(error.errorMessage, QString("no"));

        QCOMPARE(parseServerMessage({{"type", "news"}}).kind, Message::Kind::Other);
    }

    void finals() {
        ServerMessage final = parseServerMessage({{"type", "final"},
                                                  {"formatted_text", "Hello."},
                                                  {"raw_transcript", "hello"},
                                                  {"resolved_persona", "work"},
                                                  {"resolved_preset", "casual"}});
        QCOMPARE(final.kind, ServerMessage::Kind::Final);
        QCOMPARE(final.formattedText, QString("Hello."));
        QCOMPARE(final.rawTranscript, QString("hello"));
        QCOMPARE(final.resolvedPersona, QString("work"));
        QCOMPARE(final.resolvedPreset, QString("casual"));
        QVERIFY(!final.outputSuspect);
        QVERIFY(!final.formattingDegraded);
        QVERIFY2(!final.declaredClean, "a final that says nothing about its text is not declared clean");

        final = parseServerMessage({{"type", "final"}, {"formatting_degraded", false}, {"output_suspect", false}});
        QVERIFY(final.declaredClean);

        final = parseServerMessage({{"type", "final"},
                                    {"metadata", QJsonObject{{"raw_ladder_exhausted", true}, {"client_take_id", "take-1"}}},
                                    {"raw_segments", QJsonArray{"raw", "parts"}}});
        QVERIFY(final.formattingDegraded);
        QVERIFY(final.outputSuspect);
        QVERIFY(!final.declaredClean);
        QCOMPARE(final.clientTakeId, QString("take-1"));
        QCOMPARE(final.rawSegments, (QStringList{"raw", "parts"}));

        QVERIFY(parseServerMessage({{"type", "final"}, {"formatting_degraded_slices", 2.0}}).formattingDegraded);
        QVERIFY(parseServerMessage({{"type", "final"}, {"formatting_meta", QJsonObject{{"output_suspect", true}}}})
                    .outputSuspect);
    }

    void editRequests() {
        QCOMPARE(editRequest("Hello world", "make it formal", "org.gnome.TextEditor", "Text Editor"),
                 (QJsonObject{{"text", "Hello world"},
                              {"mode", "text_edit"},
                              {"persona_slug", "global"},
                              {"edit_request_text", "make it formal"},
                              {"app_bundle_id", "org.gnome.TextEditor"},
                              {"app_name", "Text Editor"}}));
        QCOMPARE(editedText({{"text", "Hello, world!"}}), QString("Hello, world!"));
        QVERIFY(editedText({}).isEmpty());
    }

    void sendWordRules() {
        QCOMPARE(Kivi::normalizeVoiceSendTrigger("  Send   now! "), QString("Send now"));
        for (const QString &valid : {QString("send"), QString("send now"), QString("भेजो"), QString(64, 'a')})
            QVERIFY2(Kivi::isValidVoiceSendTrigger(valid), qPrintable(valid));
        for (const QString &invalid : {QString(), QString("!!!"), QString(65, 'a')})
            QVERIFY2(!Kivi::isValidVoiceSendTrigger(invalid), qPrintable(invalid));
    }

    void sendWordAtTheEnd_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("trigger");
        QTest::addColumn<bool>("matched");
        QTest::addColumn<QString>("left");
        int index = 0;
        const auto row = [&](const char *text, const char *trigger, bool matched, const char *left = "") {
            QTest::addRow("%d", index++) << QString(text) << QString(trigger) << matched << QString(left);
        };
        row("hello, hello, hello, send", "send", true, "hello, hello, hello");
        row("Hello, hello, hello, send.", "send", true, "Hello, hello, hello");
        row("hello send", "send", true, "hello");
        row("hello. send", "send", true, "hello.");
        row("hello; send", "send", true, "hello");
        row("send", "send", true);
        row("SEND!", "send", true);
        row("send send", "send", true, "send");
        row("resend", "send", false);
        row("sender", "send", false);
        row("please send this", "send", false);
        row("hello send now", "send", false);
        row("object.send", "send", false);
        row("example.com/send", "send", false);
        row("hello,send", "send", false);
        row("hello, send now.", "send now", true, "hello");
        row("hello, send   now", "send now", true, "hello");
        row("नमस्ते, भेजो!", "भेजो", true, "नमस्ते");
        row("hello CAFÉ", "café", true, "hello");
    }

    void sendWordAtTheEnd() {
        QFETCH(QString, text);
        QFETCH(QString, trigger);
        const VoiceSendMatch match = stripVoiceSendTrigger(text, trigger);
        QTEST(match.matched, "matched");
        QTEST(match.matched ? match.text : QString(""), "left");
    }

    void voiceSendNeedsAKnownSafeWindow() {
        VoiceSendSettings settings;
        settings.enabled = true;
        QVERIFY(voiceSendEligible(settings, chatWindow()));
        const auto refusedWhen = [&](bool VoiceSendTarget::*field, bool value) {
            VoiceSendTarget target = chatWindow();
            target.*field = value;
            return !voiceSendEligible(settings, target);
        };
        QVERIFY(refusedWhen(&VoiceSendTarget::valid, false));
        QVERIFY(refusedWhen(&VoiceSendTarget::hasId, false));
        QVERIFY(refusedWhen(&VoiceSendTarget::hasPid, false));
        QVERIFY(refusedWhen(&VoiceSendTarget::hasTitle, false));
        QVERIFY(refusedWhen(&VoiceSendTarget::hasApp, false));
        QVERIFY(refusedWhen(&VoiceSendTarget::self, true));
        QVERIFY(refusedWhen(&VoiceSendTarget::sensitive, true));
        QVERIFY(refusedWhen(&VoiceSendTarget::sensitiveUnverified, true));
        QVERIFY(!refusedWhen(&VoiceSendTarget::terminal, true));
        settings.allowUnverifiedFocus = true;
        QVERIFY(!refusedWhen(&VoiceSendTarget::sensitiveUnverified, true));
        settings.autoPaste = false;
        QVERIFY(!voiceSendEligible(settings, chatWindow()));
        settings.autoPaste = true;
        settings.enabled = false;
        QVERIFY(!voiceSendEligible(settings, chatWindow()));
    }

    void voiceSendDecisions_data() {
        QTest::addColumn<QString>("formatted");
        QTest::addColumn<bool>("eligible");
        QTest::addColumn<bool>("pressEnter");
        QTest::addColumn<bool>("stopped");
        QTest::addColumn<bool>("terminalAllowed");
        QTest::addColumn<bool>("terminal");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("flags"); // matched, submit, warning, empty without Enter, withheld in a terminal
        QTest::newRow("sent") << "hello, send" << true << true << false << true << false << "hello" << "ms";
        QTest::newRow("no word") << "hello" << true << true << false << true << false << "hello" << "";
        QTest::newRow("word gone from the final") << "hello" << true << true << true << true << false << "hello" << "w";
        QTest::newRow("no longer eligible")
            << "hello, send" << false << true << true << true << false << "hello, send" << "w";
        QTest::newRow("empty final") << "" << true << true << true << true << false << "" << "w";
        QTest::newRow("only the word") << "send" << true << true << false << true << false << "" << "ms";
        QTest::newRow("only the word, no Enter") << "send" << true << false << false << true << false << "" << "mwe";
        QTest::newRow("no Enter") << "hello, send" << true << false << false << true << false << "hello" << "m";
        QTest::newRow("terminal") << "hello, send" << true << true << false << false << true << "hello" << "mwt";
        QTest::newRow("terminal allowed") << "hello, send" << true << true << false << true << true << "hello" << "ms";
        QTest::newRow("only the word, terminal") << "send" << true << true << false << false << true << "" << "mwet";
    }

    void voiceSendDecisions() {
        QFETCH(QString, formatted);
        QFETCH(bool, eligible);
        QFETCH(bool, pressEnter);
        QFETCH(bool, stopped);
        QFETCH(bool, terminalAllowed);
        QFETCH(bool, terminal);
        const VoiceSendDecision decision =
            resolveVoiceSend(formatted, "send", eligible, pressEnter, terminalAllowed, terminal, stopped);
        QTEST(decision.text, "text");
        const QString flags = QString(decision.matched ? "m" : "") + (decision.submit ? "s" : "")
                              + (decision.warning ? "w" : "") + (decision.emptyNoEnter ? "e" : "")
                              + (decision.terminalWithheld ? "t" : "");
        QTEST(flags, "flags");
        QCOMPARE(voiceSendWarning(decision, formatted).isEmpty(), !decision.warning);
    }

    void voiceSendFollowsTheSettings() {
        Settings settings;
        settings.voiceSendEnabled = true;
        VoiceSend voice(settings, chatWindow());
        QVERIFY(voice.needsFocusCheck());
        QVERIFY2(!voice.shouldStop("hello send", settings), "it stopped before the field was checked");
        voice.focusChecked(false, false);
        QVERIFY(voice.shouldStop("hello send", settings));
        Settings off = settings;
        off.voiceSendEnabled = false;
        QVERIFY(!voice.shouldStop("hello send", off));
        QVERIFY(!voice.resolve("hello, send", off).matched);
        voice.focusChecked(true, false);
        QVERIFY(!voice.shouldStop("hello send", settings));

        settings.voiceSendAutoStop = false;
        VoiceSend manual(settings, chatWindow());
        manual.focusChecked(false, false);
        QVERIFY(!manual.shouldStop("hello send", settings));
        QVERIFY(manual.resolve("hello, send", settings).submit);
    }

    void aDecomposedSendWordMatchesAComposedTrigger() {
        const QString composed = QString::fromUtf8("café");
        const QString decomposed = composed.normalized(QString::NormalizationForm_D);
        QVERIFY(decomposed != composed);
        const VoiceSendMatch spoken = stripVoiceSendTrigger("hello " + decomposed, composed);
        QVERIFY(spoken.matched);
        QCOMPARE(spoken.text, "hello");
        const VoiceSendMatch asked = stripVoiceSendTrigger("hello " + composed, decomposed);
        QVERIFY(asked.matched);
        QCOMPARE(asked.text, "hello");
    }

    void aPartialWithoutTheSendWordDoesNotStop() {
        Settings settings;
        settings.voiceSendEnabled = true;
        VoiceSend voice(settings, chatWindow());
        voice.focusChecked(false, false);
        QVERIFY(voice.shouldStop("please send", settings));
        QVERIFY(!voice.shouldStop("please", settings));
    }

    void voiceSendWarnings_data() {
        QTest::addColumn<QString>("formatted");
        QTest::addColumn<bool>("pressEnter");
        QTest::addColumn<bool>("terminalAllowed");
        QTest::addColumn<bool>("terminal");
        QTest::addColumn<bool>("stopped");
        QTest::addColumn<QString>("warning");
        QTest::newRow("empty final")
            << "   " << true << true << false << true
            << "Kivi stopped on the send word, but the final text was empty. Nothing was sent.";
        QTest::newRow("word missing")
            << "hello" << true << true << false << true
            << "Kivi stopped on the send word, but the final transcript did not end with it. Nothing was sent.";
        QTest::newRow("only the word, no Enter")
            << "send" << false << true << false << false
            << "Voice send is set not to press Enter, and the trigger left no text to paste.";
        QTest::newRow("terminal") << "hello, send" << true << false << true << false
                                  << "Kivi pasted the text without pressing Enter in a terminal. "
                                     "Turn on Enter in terminals in Settings to allow it.";
        QTest::newRow("only the word, terminal")
            << "send" << true << false << true << false
            << "The trigger left no text to paste, and Kivi didn't press Enter in a terminal.";
    }

    void voiceSendWarnings() {
        QFETCH(QString, formatted);
        QFETCH(bool, pressEnter);
        QFETCH(bool, terminalAllowed);
        QFETCH(bool, terminal);
        QFETCH(bool, stopped);
        const VoiceSendDecision decision =
            resolveVoiceSend(formatted, "send", true, pressEnter, terminalAllowed, terminal, stopped);
        QTEST(voiceSendWarning(decision, formatted).english(), "warning");
    }
};

QTEST_GUILESS_MAIN(TakeWireTests)
#include "take_wire_tests.moc"
