// What Hey Kivi sends, what it accepts back, and what it remembers between requests.

#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "take/heykivi/conversation.h"
#include "take/heykivi/presentation.h"
#include "take/heykivi/rules.h"
#include "take/heykivi/store.h"

#include "support/heykivi.h"

using namespace kivi::take::heykivi;
using namespace support;

namespace {

Ask ask(const QString &instruction, const QString &targetKind = {}, const QString &text = {}) {
    Ask ask;
    ask.instruction = instruction;
    ask.appId = "org.gnome.TextEditor";
    ask.appName = "Text Editor";
    ask.targetKind = targetKind;
    ask.text = text;
    return ask;
}

Applied exchange(const Conversation &conversation, const Ask &asked, QJsonObject envelope) {
    const Request request = buildRequest(conversation, asked);
    const auto reply = parseReply(replyJson(request.requestId, envelope));
    if (!reply)
        return {"unreadable", {}, OutcomeKind::Author, {}, {}, {}, {}, {}, {}, false, {}};
    return applyReply(request, *reply);
}

} // namespace

class HeyKiviConversationTests : public QObject {
    Q_OBJECT

private slots:
    void firstRequestCarriesTheTargetAndNeverAllowsEvidence() {
        Ask asked = ask("make it shorter", "active_host_selection", "a long sentence");
        asked.targetIsEditable = true;
        asked.targetCanReplace = true;
        asked.screen = {{"focused_field", QJsonObject{{"role", "AXTextArea"}}}, {"cursor_context", QJsonObject{}}};
        const QJsonObject body = buildRequest({}, asked).body;

        QCOMPARE(body.value("text").toString(), "a long sentence");
        QCOMPARE(body.value("mode").toString(), "text_edit");
        QCOMPARE(body.value("edit_request_text").toString(), "make it shorter");
        QCOMPARE(body.value("hey_kivi_envelope").toBool(), true);
        QCOMPARE(body.value("hey_kivi_response_version").toInt(), 2);
        QCOMPARE(body.value("target_kind").toString(), "active_host_selection");
        QCOMPARE(body.value("target_can_replace").toBool(), true);
        QCOMPARE(body.value("evidence_capture_enabled").toBool(true), false);
        QCOMPARE(body.value("suppress_persistence").toBool(), true);
        QVERIFY(body.contains("focused_field"));
        QVERIFY(!body.contains("cursor_context"));
        QVERIFY(!body.contains("session_id"));
        QVERIFY(!body.value("logical_session_ledger").toObject().contains("session"));
    }

    void aFollowUpSendsTheTurnsSoFar() {
        const Applied first = exchange({}, ask("write a greeting"), authorEnvelope("new", "Hello there", "orb"));
        QCOMPARE(first.failure, "");
        Conversation conversation = first.conversation;
        conversation.placed(first.turnId, "verified", {}, {});

        const Request next = buildRequest(conversation, ask("warmer"));
        QCOMPARE(next.body.value("session_id").toString(), conversation.sessionId);
        const QJsonObject session = next.body.value("logical_session_ledger").toObject().value("session").toObject();
        QCOMPARE(session.value("current_text").toString(), "Hello there");
        const QJsonObject row = session.value("rows").toArray().first().toObject();
        QCOMPARE(row.value("instruction_text").toString(), "write a greeting");
        QCOMPARE(row.value("outcome").toObject().value("placement_status").toString(), "verified");
        const QJsonObject legacy = next.body.value("session_ledger").toObject().value("session").toObject();
        QCOMPARE(legacy.value("turns").toArray().first().toObject().value("state").toString(), "completed");
    }

    void aQuestionIsAnsweredInTheSameTurn() {
        const Applied asked = exchange({}, ask("email Sam"), clarifyEnvelope("new", "Which Sam?"));
        QCOMPARE(asked.failure, "");
        QCOMPARE(asked.kind, OutcomeKind::Clarify);
        QVERIFY(asked.conversation.pendingTurn());

        const Request answer = buildRequest(asked.conversation, ask("Sam Lee"));
        QVERIFY(answer.answersQuestion);
        QCOMPARE(answer.body.value("pending_exchange").toObject().value("answer").toString(), "Sam Lee");

        QJsonObject envelope = authorEnvelope("continue", "Dear Sam", "orb");
        envelope.insert("exchange_id", "exchange-1");
        const auto reply = parseReply(replyJson(answer.requestId, envelope));
        QVERIFY(reply);
        const Applied done = applyReply(answer, *reply);
        QCOMPARE(done.failure, "");
        QCOMPARE(done.conversation.turns.size(), 1);
        QCOMPARE(done.turnId, asked.turnId);
        QVERIFY(!done.conversation.pendingTurn());
        QCOMPARE(done.conversation.turns.first().clarifications.first().answerText, "Sam Lee");
    }

    void answeringAQuestionLeavesItsTopicAsItWas() {
        const Applied asked = exchange({}, ask("email Sam"), clarifyEnvelope("new", "Which Sam?"));
        QJsonObject reply = authorEnvelope("continue", "Dear Sam Lee", "orb");
        reply.insert("exchange_id", "exchange-1");
        Ask elsewhere = ask("Sam Lee");
        elsewhere.appId = "org.mozilla.firefox";
        const Applied answered = exchange(asked.conversation, elsewhere, reply);
        QCOMPARE(answered.failure, "");
        QCOMPARE(answered.conversation.turns.size(), 1);
        QCOMPARE(answered.conversation.turns.first().relation, "new");
        QCOMPARE(answered.conversation.turns.first().appId, asked.conversation.turns.first().appId);
    }

    void aLongSelectionIsSentWholeAndShownCut() {
        const QString selection = QStringLiteral("e\u0301").repeated(900);
        const Applied first = exchange({}, ask("shorten", "active_host_selection", selection),
                                       authorEnvelope("new", "Short", "orb"));
        const QJsonObject row = buildRequest(first.conversation, ask("again"))
                                    .body.value("logical_session_ledger").toObject()
                                    .value("session").toObject().value("rows").toArray().first().toObject();
        const QJsonObject source = row.value("selected_source").toObject();
        QCOMPARE(source.value("text_preview").toString(), selection);
        QCOMPARE(source.value("is_truncated").toBool(), true);

        Presentation presentation;
        presentation.expanded = true;
        const QVariantMap shown = sections(first.conversation, presentation).at(1).toMap();
        QCOMPARE(shown.value("text").toString(), QStringLiteral("e\u0301").repeated(600) + QStringLiteral("…"));
        QCOMPARE(shown.value("detail").toString(), "Showing part of your selection");
    }

    void onlyTheVerdictsTheStateAllowsAreAccepted_data() {
        QTest::addColumn<QString>("state");
        QTest::addColumn<QStringList>("accepted");
        QTest::newRow("no session") << "none" << QStringList{"new", "reset"};
        QTest::newRow("a session") << "committed"
                                   << QStringList{"continue", "candidate", "cancel_committed", "reset"};
        QTest::newRow("a side topic") << "side"
                                      << QStringList{"continue", "replace_candidate", "new", "cancel_candidate",
                                                     "reset"};
    }

    void onlyTheVerdictsTheStateAllowsAreAccepted() {
        QFETCH(QString, state);
        QFETCH(QStringList, accepted);
        Conversation conversation;
        if (state != "none")
            conversation = exchange({}, ask("one"), authorEnvelope("new", "One", "orb")).conversation;
        if (state == "side")
            conversation = exchange(conversation, ask("two"), authorEnvelope("candidate", "Two", "orb")).conversation;

        for (const QString verdict : {"new", "continue", "candidate", "replace_candidate", "cancel_candidate",
                                      "cancel_committed", "reset"}) {
            const bool cancels = verdict.startsWith("cancel") || verdict == "reset";
            const QJsonObject envelope = cancels ? declineEnvelope(verdict, "Stopped.")
                                                 : authorEnvelope(verdict, "Three", "orb");
            const Applied applied = exchange(conversation, ask("three"), envelope);
            QVERIFY2(applied.failure.isEmpty() == accepted.contains(verdict), qPrintable(verdict));
        }
    }

    void aSideTopicThatContinuesIsDroppedAndOneThatBecomesNewStays() {
        Conversation conversation = exchange({}, ask("one"), authorEnvelope("new", "One", "orb")).conversation;
        conversation = exchange(conversation, ask("two"), authorEnvelope("candidate", "Two", "orb")).conversation;
        QCOMPARE(conversation.turns.size(), 2);

        const Applied back = exchange(conversation, ask("three"), authorEnvelope("continue", "Three", "orb"));
        QCOMPARE(back.conversation.turns.size(), 2);
        QCOMPARE(back.conversation.turns.at(0).text, "One");
        QCOMPARE(back.conversation.turns.at(1).text, "Three");

        const Applied moved = exchange(conversation, ask("three"), authorEnvelope("new", "Three", "orb"));
        QVERIFY(moved.conversation.sessionId != conversation.sessionId);
        QCOMPARE(moved.conversation.turns.at(0).text, "Two");
        QCOMPARE(moved.conversation.turns.at(1).text, "Three");
    }

    void onlyTheLastFiveTurnsAreKept() {
        Conversation conversation = exchange({}, ask("1"), authorEnvelope("new", "1", "orb")).conversation;
        for (int i = 2; i <= 7; ++i)
            conversation = exchange(conversation, ask(QString::number(i)),
                                    authorEnvelope("continue", QString::number(i), "orb"))
                               .conversation;
        QCOMPARE(conversation.turns.size(), 5);
        QCOMPARE(conversation.totalTurns, 7);
        Presentation expanded;
        expanded.expanded = true;
        QCOMPARE(sections(conversation, expanded).first().toMap().value("text").toString(),
                 "Earlier messages aren’t available");
    }

    void placementsTheTargetCannotTakeStayInTheBox_data() {
        QTest::addColumn<QString>("targetKind");
        QTest::addColumn<QString>("placement");
        QTest::addColumn<QString>("regime");
        QTest::addColumn<QString>("expected");
        QTest::newRow("replace a selection") << "active_host_selection" << "replace_target" << "edit" << "replace_target";
        QTest::newRow("replace the last paste") << "last_kivi_paste" << "replace_target" << "edit" << "replace_target";
        QTest::newRow("replace nothing") << "" << "replace_target" << "edit" << "orb";
        QTest::newRow("replace a caret") << "focused_destination" << "replace_target" << "generate" << "orb";
        QTest::newRow("insert new writing") << "focused_destination" << "insert_at_caret" << "generate"
                                            << "insert_at_caret";
        QTest::newRow("insert an edit") << "active_host_selection" << "insert_at_caret" << "edit" << "orb";
    }

    void placementsTheTargetCannotTakeStayInTheBox() {
        QFETCH(QString, targetKind);
        QFETCH(QString, placement);
        QFETCH(QString, regime);
        QFETCH(QString, expected);
        const Applied applied = exchange({}, ask("go", targetKind, "text"),
                                         authorEnvelope("new", "Result", placement, regime));
        QCOMPARE(applied.failure, "");
        QCOMPARE(applied.placement, expected);
    }

    void repliesOutsideTheContractAreRefused() {
        const auto unreadable = [](QJsonObject envelope) {
            return !parseReply(replyJson("request", envelope)).has_value();
        };
        QJsonObject extra = authorEnvelope("new", "Text", "orb");
        extra.insert("surprise", 1);
        QVERIFY(unreadable(extra));

        QJsonObject twoSteps = authorEnvelope("new", "Text", "orb");
        QJsonArray steps = twoSteps.value("steps").toArray();
        steps.append(steps.first());
        twoSteps.insert("steps", steps);
        QVERIFY(unreadable(twoSteps));

        QVERIFY(unreadable(authorEnvelope("new", "Text", "somewhere_else")));
        QVERIFY(unreadable(authorEnvelope("sideways", "Text", "orb")));
        QVERIFY(unreadable(authorEnvelope("new", QString(40001, 'a'), "orb")));
        QVERIFY(unreadable(declineEnvelope("new", QString())));
        QVERIFY(!unreadable(authorEnvelope("new", "Text", "orb")));
    }

    void anotherRequestsReplyIsRefused() {
        const Request request = buildRequest({}, ask("go"));
        const auto reply = parseReply(replyJson("someone-else", authorEnvelope("new", "Text", "orb")));
        QVERIFY(reply);
        QCOMPARE(applyReply(request, *reply).failure, "HEY_KIVI_REQUEST_ID_MISMATCH");
    }

    void theServiceHasToOfferHeyKivi() {
        const auto ready = [](int version, bool enabled) {
            return readySupportsHeyKivi(
                {{"contracts", QJsonObject{{"hey_kivi_edit", version}, {"hey_kivi_edit_enabled", enabled}}}});
        };
        QVERIFY(ready(1, true));
        QVERIFY(!ready(0, true));
        QVERIFY(!ready(1, false));
        QVERIFY(!readySupportsHeyKivi({}));
    }

    void aConversationComesBackForItsOwnerOnlyAndEncrypted() {
        QTemporaryDir dir;
        qputenv("KIVI_DATA_DIR", dir.path().toUtf8());
        ConversationStore store(dir.path() + "/conversation");
        Conversation conversation =
            exchange({}, ask("write a secret", "active_host_selection", "picked words"), clarifyEnvelope("new", "Why?"))
                .conversation;
        store.save(conversation, "user/org");

        QFile file(dir.path() + "/conversation");
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("secret"));
        const Conversation restored = store.load("user/org");
        QCOMPARE(restored.toJson(), conversation.toJson());
        QVERIFY(restored.pendingTurn());
        QVERIFY(store.load("someone/else").isEmpty());
        store.clear();
        QVERIFY(store.load("user/org").isEmpty());
    }

    void aConversationWhoseKeyCannotBeReadIsNotReplaced() {
        QTemporaryDir dir;
        qputenv("KIVI_DATA_DIR", dir.path().toUtf8());
        const QString path = dir.path() + "/conversation", key = dir.path() + "/keys/hey-kivi.key";
        const Conversation kept = exchange({}, ask("say hello"), authorEnvelope("new", "Hello.", "insert_at_caret"))
                                      .conversation;
        ConversationStore(path).save(kept, "user/org");

        QVERIFY(QFile::rename(key, key + ".away"));
        QVERIFY(QDir().mkpath(key));
        ConversationStore(path).save(
            exchange({}, ask("say bye"), authorEnvelope("new", "Bye.", "insert_at_caret")).conversation, "user/org");

        QVERIFY(QDir().rmdir(key));
        QVERIFY(QFile::rename(key + ".away", key));
        QCOMPARE(ConversationStore(path).load("user/org").toJson(), kept.toJson());
    }

    void appIdsAreSafeForTheWire() {
        QCOMPARE(wireAppId("org.mozilla.firefox"), "org.mozilla.firefox");
        QCOMPARE(wireAppId(""), "unknown");
        QVERIFY(wireAppId("my app").startsWith("my_app+"));
        QCOMPARE(wireAppId(QString(200, 'a')).size(), 160);
    }

    void surfacesAreToldApart() {
        QCOMPARE(surfaceOf("Code", "main.cpp"), Surface::CodeEditor);
        QCOMPARE(surfaceOf("jetbrains-idea", "x"), Surface::CodeEditor);
        QCOMPARE(surfaceOf("firefox", "Budget - Google Sheets — Mozilla Firefox"), Surface::Spreadsheet);
        QCOMPARE(surfaceOf("libreoffice-calc", "x"), Surface::Spreadsheet);
        QCOMPARE(surfaceOf("google-chrome", "Home – Figma - Google Chrome"), Surface::Canvas);
        QCOMPARE(surfaceOf("org.gnome.TextEditor", "Notes about Google Sheets"), Surface::Plain);
        QVERIFY(isMonacoEditor("chromium", "a.ts - Visual Studio Code - Chromium"));
    }

    void markupIsNotPlainText() {
        QVERIFY(isPlainText("Just a sentence, 2 * 3 = 6."));
        for (const QString text : {"**bold**", "# Title", "- item", "1. item", "> quote", "see https://kivi.example"})
            QVERIFY2(!isPlainText(text), qPrintable(text));
    }

    void edgeSpacesOfASelectionSurvive() {
        QCOMPARE(keepEdgeSpaces("  word ", "Word"), "  Word ");
        QCOMPARE(keepEdgeSpaces("word", "Word"), "Word");
        QCOMPARE(keepEdgeSpaces(" word ", " Word "), " Word ");
    }

    void undoNeedsExactlyOneCleanReplacement() {
        const auto plan = undoPlan("Hi old friend", "Hi new friend", "new");
        QVERIFY(plan);
        QCOMPARE(plan->start, 3);
        QCOMPARE(plan->original, "old");
        QVERIFY(!undoPlan("a old", "new new", "new"));
        QVERIFY(!undoPlan("Hi old friend", "Yo new friend", "new"));
        QVERIFY(!undoPlan("same", "same", "same"));
    }

    void theLastDictationIsForgottenAfterAQuarterHour() {
        LastDictations memory;
        memory.remember({"editor", "field", "raw", "Pasted.", "Pasted.", 1000});
        QVERIFY(memory.find("editor", 1000 + LastDictations::kMaxAgeMs));
        QVERIFY(!memory.find("editor", 1001 + LastDictations::kMaxAgeMs));
        for (int i = 0; i < LastDictations::kApps; ++i)
            memory.remember({QString::number(i), {}, {}, "x", "x", 1000});
        QVERIFY(!memory.find("editor", 1000));
    }
};

QTEST_GUILESS_MAIN(HeyKiviConversationTests)
#include "heykivi_conversation_tests.moc"
