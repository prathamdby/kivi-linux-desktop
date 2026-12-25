// Hey Kivi from the key to the text field and back, over a fake desktop and account.

#include <QTemporaryDir>
#include <QVariantMap>
#include <QtTest>

#include "take/heykivi/controller.h"

#include "support/heykivi_ports.h"

using namespace kivi::take::heykivi;
using namespace support;

namespace {

Kivi::Timings shortTimings() {
    Kivi::Timings timings;
    timings.heyKivi = {40, 20, 1, 100, 200, 2000, {1, 1, 1, 1}, {1, 1, 1, 1, 1}};
    return timings;
}

struct Rig {
    QTemporaryDir dir;
    FakePort desktop;
    FakeAccountPort account;
    Controller kivi{desktop, account, dir.path() + "/conversation", shortTimings()};

    Rig() {
        qputenv("KIVI_DATA_DIR", dir.path().toUtf8());
        desktop.focus("org.gnome.TextEditor");
    }

    void say(const QString &instruction) {
        kivi.keyDown();
        QTest::qWait(10);
        kivi.instruction(instruction);
    }
    bool settled() {
        return QTest::qWaitFor([this] { return !kivi.isBusy(); }, 2000);
    }
    QStringList roles() const {
        QStringList roles;
        for (const QVariant &section : kivi.box().value("sections").toList())
            roles << section.toMap().value("role").toString();
        return roles;
    }
    QString text(const QString &role) const {
        for (const QVariant &section : kivi.box().value("sections").toList()) {
            if (section.toMap().value("role").toString() == role)
                return section.toMap().value("text").toString();
        }
        return QString();
    }
    bool open() const { return kivi.box().value("open").toBool(); }
    void rewriteSelection() {
        desktop.field.set("Hello big world");
        desktop.field.select("big");
        account.envelope = authorEnvelope("new", "small", "replace_target", "edit");
        say("make it small");
    }
};

} // namespace

class HeyKiviControllerTests : public QObject {
    Q_OBJECT

private slots:
    void aSelectionIsRewrittenInPlaceAndCanBePutBack() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.paths, (QStringList{"ready", "v1/edit"}));
        QCOMPARE(rig.account.usage, 1);
        const QJsonObject body = rig.account.bodies.constFirst();
        QCOMPARE(body.value("text").toString(), "big");
        QCOMPARE(body.value("target_kind").toString(), "active_host_selection");
        QCOMPARE(rig.desktop.field.value, "Hello small world");
        QTRY_COMPARE(rig.text("button"), "Undo");
        QVERIFY(!rig.open());
        rig.kivi.openBox();

        rig.kivi.undo();
        QTRY_COMPARE(rig.desktop.field.value, "Hello big world");
        QTRY_VERIFY(rig.text("receipt").endsWith("Put back"));
    }

    void undoLeavesTextThatChangedSince() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.text("button"), "Undo");
        rig.desktop.field.set("Hello small world!");

        rig.kivi.undo();
        QTRY_COMPARE(rig.text("button"), "Copy original");
        QCOMPARE(rig.desktop.field.value, "Hello small world!");
        rig.kivi.copyOriginal();
        QCOMPARE(rig.desktop.copied, QStringList{"big"});
    }

    void undoLeavesTextInAWindowNoLongerInFront() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.text("button"), "Undo");
        rig.desktop.focus("firefox", "window-2");

        rig.kivi.undo();
        QTRY_COMPARE(rig.text("button"), "Copy original");
        QCOMPARE(rig.desktop.delivered, QStringList{"small"});
    }

    void newWritingGoesAtTheCaret() {
        Rig rig;
        rig.desktop.field.set("Dear Sam, ");
        rig.account.envelope = authorEnvelope("new", "see you Monday.", "insert_at_caret");
        rig.say("say when we meet");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
        QTRY_COMPARE(rig.desktop.field.value, "Dear Sam, see you Monday.");
    }

    void withNoKnownAppTheAnswerStaysInKivi() {
        Rig rig;
        rig.desktop.window.reset();
        rig.account.envelope = authorEnvelope("new", "Paris.", "orb");
        rig.say("capital of France");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("app_bundle_id").toString(), "unknown");
        QCOMPARE(rig.text("answer"), "Paris.");
        QVERIFY(rig.desktop.delivered.isEmpty());
    }

    void aPasswordFieldIsNeverReadCopiedOrTypedInto() {
        Rig rig;
        rig.desktop.field.set("hunter2");
        rig.desktop.field.secure = true;
        rig.account.envelope = authorEnvelope("new", "A passphrase", "insert_at_caret");
        rig.say("write a passphrase");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "");
        QCOMPARE(rig.desktop.probes, 0);
        QTRY_COMPARE(rig.text("answer"), "A passphrase");
        QVERIFY(rig.desktop.delivered.isEmpty());
    }

    void aTerminalIsNeverSentACopyKey() {
        Rig rig;
        rig.desktop.focus("kitty");
        rig.desktop.field.terminal = true;
        rig.account.envelope = authorEnvelope("new", "ls -la", "orb");
        rig.say("list every file");
        QVERIFY(rig.settled());
        QCOMPARE(rig.desktop.probes, 0);
    }

    void aSpreadsheetSelectionIsNeverWrittenBack() {
        Rig rig;
        rig.desktop.focus("libreoffice-calc");
        rig.desktop.field.set("1\t2");
        rig.desktop.field.select("1\t2");
        rig.account.envelope = authorEnvelope("new", "3", "replace_target", "edit");
        rig.say("add them");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_can_replace").toBool(true), false);
        QTRY_COMPARE(rig.text("answer"), "3");
        QVERIFY(rig.desktop.delivered.isEmpty());
    }

    void theLastDictationIsRewrittenOnlyWhereItCanBeReadBack() {
        for (const bool readable : {true, false}) {
            Rig rig;
            rig.desktop.field.set("See you at five.");
            rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
            QTest::qWait(10);
            rig.desktop.field.readable = readable;
            rig.account.envelope = authorEnvelope("new", "See you at six.", "replace_target", "edit");
            rig.say("make it six");
            QVERIFY(rig.settled());
            QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "last_kivi_paste");
            QTest::qWait(20);
            QCOMPARE(rig.desktop.field.value, readable ? "See you at six." : "See you at five.");
        }
    }

    void cancellingPutsTheCaretBackWhereItWas() {
        Rig rig;
        rig.desktop.field.set("See you at five. Bye.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.kivi.keyDown();
        QTRY_COMPARE(rig.desktop.field.selection(), "See you at five.");
        rig.kivi.cancel();
        QTRY_COMPARE(rig.desktop.field.selection(), "");
        QCOMPARE(rig.desktop.field.caret, 21);
    }

    void aQuestionIsAnsweredByTyping() {
        Rig rig;
        rig.account.envelope = clarifyEnvelope("new", "Who is it to?");
        rig.say("write an invite");
        QVERIFY(rig.settled());
        QCOMPARE(rig.roles(), (QStringList{"question", "input"}));

        rig.account.envelope = authorEnvelope("continue", "Dear Sam, come over.", "orb");
        rig.kivi.answer("Sam");
        QVERIFY(rig.settled());
        const QJsonObject body = rig.account.bodies.constLast();
        QCOMPARE(body.value("input").toString(), "typed");
        QCOMPARE(body.value("pending_exchange").toObject().value("answer").toString(), "Sam");
        QCOMPARE(rig.text("answer"), "Dear Sam, come over.");
    }

    void aDictationThatHeardWordsEndsTheConversation() {
        Rig rig;
        rig.desktop.window.reset();
        rig.account.envelope = authorEnvelope("new", "Paris.", "orb");
        rig.say("capital of France");
        QVERIFY(rig.settled());
        rig.kivi.dictationHeard();
        QVERIFY(!rig.open());
        QVERIFY(rig.roles().isEmpty());
    }

    void failuresSayWhatHappened_data() {
        QTest::addColumn<int>("ready");
        QTest::addColumn<int>("status");
        QTest::addColumn<bool>("silent");
        QTest::addColumn<QString>("line");
        QTest::newRow("no network") << 0 << 200 << false << "Connection lost. Check your internet and try again.";
        QTest::newRow("refused") << 200 << 500 << false << "Couldn’t complete that request. Try again.";
        QTest::newRow("no reply") << 200 << 200 << true << "Kivi took too long. Try again.";
    }

    void failuresSayWhatHappened() {
        QFETCH(int, ready);
        QFETCH(int, status);
        QFETCH(bool, silent);
        QFETCH(QString, line);
        Rig rig;
        rig.account.readyStatus = ready;
        rig.account.status = status;
        rig.account.silent = silent;
        rig.say("capital of France");
        QVERIFY(rig.settled());
        QCOMPARE(rig.text("error"), line);
    }

    void cancellingDuringTheReadyCheckSaysNothingLater() {
        Rig rig;
        rig.account.silentReady = true;
        rig.say("capital of France");
        QTRY_COMPARE(rig.account.paths, QStringList{"ready"});
        rig.kivi.cancel();
        QTest::qWait(150);
        QVERIFY(!rig.open());
        QVERIFY(rig.text("error").isEmpty());
    }

    void screenContextGoesWithTheRequestOnlyWhileTheFieldIsUnchanged() {
        for (const bool moved : {false, true}) {
            Rig rig;
            rig.kivi.setScreenContext(true);
            rig.desktop.field.set("Hello big world");
            rig.desktop.field.select("big");
            rig.desktop.field.wire = {{"app_pid", 42}, {"role", "AXTextArea"}, {"title", "Notes"}};
            rig.desktop.screen.hasFocusedField = true;
            rig.desktop.screen.focusedField.appPid = 42;
            rig.desktop.screen.focusedField.role = "AXTextArea";
            rig.desktop.screen.focusedField.title = moved ? "Search" : "Notes";
            rig.desktop.screen.screenNodes = {Kivi::ScreenNode{}};
            rig.account.envelope = authorEnvelope("new", "small", "replace_target", "edit");
            rig.say("make it small");
            QVERIFY(rig.settled());
            const QJsonObject body = rig.account.bodies.constFirst();
            QCOMPARE(body.value("focused_field").toObject().value("title").toString(), "Notes");
            QCOMPARE(body.contains("screen_nodes"), !moved);
            QCOMPARE(body.value("target_kind").toString(), moved ? "orb_text" : "active_host_selection");
            QTest::qWait(20);
            QCOMPARE(rig.desktop.field.value, moved ? "Hello big world" : "Hello small world");
        }
    }

    void anUnreadSelectionIsNeverSwappedForTheLastDictation() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.desktop.unknownCopies = 2;
        rig.account.envelope = authorEnvelope("new", "Six.", "replace_target", "edit");
        rig.say("make it six");
        QVERIFY(rig.settled());
        const QJsonObject body = rig.account.bodies.constFirst();
        QVERIFY(!body.contains("target_kind"));
        QCOMPARE(body.value("text").toString(), "");
        QCOMPARE(rig.desktop.field.selection(), "");
        QVERIFY(rig.desktop.delivered.isEmpty());
        QCOMPARE(rig.desktop.probes, 2);
        QVERIFY(rig.text("receipt") == "Not pasted");
    }

    void aDictationThatCannotBeFoundIsNotRewritten() {
        Rig rig;
        rig.desktop.field.readable = false;
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.desktop.field.readable = true;
        rig.desktop.field.set("Something else");
        rig.account.envelope = authorEnvelope("new", "Six.", "replace_target", "edit");
        rig.say("make it six");
        QVERIFY(rig.settled());
        QVERIFY(!rig.account.bodies.constFirst().contains("target_kind"));
        QTest::qWait(20);
        QCOMPARE(rig.desktop.field.value, "Something else");
    }

    void aDictationEditedSinceIsSimplyForgotten() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.desktop.field.set("See you at five. And six.");
        rig.say("say goodbye");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
    }

    void anOpenBoxDoesNotTakeOverAFieldThatIsThere() {
        Rig rig;
        rig.kivi.showKeptText("Kept words", {});
        rig.say("add a greeting");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "");
    }

    void withKiviInFrontTheOpenBoxIsWhatGetsEdited() {
        Rig rig;
        rig.kivi.showKeptText("Kept words", {});
        rig.desktop.focus("kivi");
        rig.say("shorter");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "Kept words");
    }

    void signingOutDuringAFieldReadRemembersNothing() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        rig.kivi.forget();
        QTest::qWait(10);
        rig.say("make it six");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
    }

    void aDictationStillBeingReadBackCanAlreadyBeRewritten() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.desktop.slowReads = 1;
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        rig.account.envelope = authorEnvelope("new", "See you at six.", "replace_target", "edit");
        rig.say("make it six");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "last_kivi_paste");
        QTest::qWait(250);
        rig.say("again");
        QVERIFY(rig.settled());
        QVERIFY(rig.account.bodies.constLast().value("target_kind").toString() != "last_kivi_paste");
    }

    void aSelectionJustRewrittenIsNotTakenAgain() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.desktop.field.value, "Hello small world");
        rig.desktop.field.set("Hello big world");
        rig.desktop.field.select("big");
        rig.desktop.copyable = "";
        rig.say("make it smaller");
        QVERIFY(rig.settled());
        QVERIFY(rig.account.bodies.constLast().value("target_kind").toString() != "active_host_selection");
    }

    void aDictationKiviSelectedDoesNotBlockNewWriting() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.account.envelope = authorEnvelope("new", " Bring snacks.", "insert_at_caret");
        rig.say("add that they should bring snacks");
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.desktop.field.value, "See you at five. Bring snacks.");
    }

    void aDictationNotReadBackIsLeftAloneInAnotherField() {
        Rig rig;
        rig.desktop.field.set("");
        rig.kivi.dictationDelivered(*rig.desktop.window, "six", "Six.");
        QTest::qWait(10);
        rig.desktop.field.id = "other-field";
        rig.desktop.field.set("Six.");
        rig.account.envelope = authorEnvelope("new", "Seven.", "replace_target", "edit");
        rig.say("make it seven");
        QVERIFY(rig.settled());
        QTest::qWait(20);
        QCOMPARE(rig.desktop.field.value, "Six.");
        QCOMPARE(rig.desktop.field.selection(), "");
    }

    void cancellingAnUndoUnderWayLeavesNothingSelected() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.desktop.field.value, "Hello small world");
        rig.desktop.slowSelectReply = true;
        rig.kivi.undo();
        QTRY_COMPARE(rig.desktop.field.selection(), "small");
        rig.kivi.cancel();
        QTRY_COMPARE(rig.desktop.field.selection(), "");
        QTest::qWait(250);
        QCOMPARE(rig.desktop.field.value, "Hello small world");
    }

    void aSelectionThatMovesBeforeThePasteIsNotTypedOver() {
        Rig rig;
        rig.desktop.beforePaste = [&rig] { rig.desktop.field.select("world"); };
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_VERIFY(rig.open());
        QCOMPARE(rig.desktop.field.value, "Hello big world");
        QVERIFY(rig.desktop.delivered.isEmpty());
    }

    void undoDoesNotTypeOverASelectionThatMoved() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.desktop.field.value, "Hello small world");
        rig.desktop.beforePaste = [&rig] { rig.desktop.field.select("world"); };
        rig.kivi.undo();
        QTRY_COMPARE(rig.desktop.delivered.size(), 1);
        QTest::qWait(30);
        QCOMPARE(rig.desktop.field.value, "Hello small world");
    }

    void aDictationReadBackDoesNotStopWritingInAnotherField() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.desktop.field.id = "other-field";
        rig.desktop.field.set("Meeting notes. ");
        rig.account.envelope = authorEnvelope("new", "Bring snacks.", "insert_at_caret");
        rig.say("ask them to bring snacks");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
        QTRY_COMPARE(rig.desktop.field.value, "Meeting notes. Bring snacks.");
    }

    void aDictationLetsGoOfWhatKiviHadSelected() {
        Rig rig;
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.account.envelope = clarifyEnvelope("new", "Earlier or later?");
        rig.say("move it");
        QVERIFY(rig.settled());
        QCOMPARE(rig.desktop.field.selection(), "See you at five.");
        rig.kivi.dictationHeard();
        QTRY_COMPARE(rig.desktop.field.selection(), "");
    }

    void destroyingItMidWriteTypesNothingMore() {
        QTemporaryDir dir;
        FakePort desktop;
        FakeAccountPort account;
        desktop.focus("org.gnome.TextEditor");
        account.envelope = authorEnvelope("new", "Hello.", "insert_at_caret");
        qputenv("KIVI_DATA_DIR", dir.path().toUtf8());
        auto kivi = std::make_unique<Controller>(desktop, account, dir.path() + "/conversation", shortTimings());
        kivi->keyDown();
        QTest::qWait(10);
        desktop.slowReads = 1;
        kivi->instruction("say hello");
        QTRY_COMPARE(desktop.slowReads, 0);
        kivi.reset();
        QTest::qWait(250);
        QVERIFY(desktop.delivered.isEmpty());
    }

    void theReadyDeadlineOutlivesTheReadyReply() {
        Rig rig;
        rig.desktop.field.set("Hello");
        rig.account.envelope = authorEnvelope("new", "Hi.", "insert_at_caret");
        rig.say("say hi");
        QVERIFY(rig.settled());
        QVERIFY(rig.account.readyContextOutlivedReply);
        QTRY_COMPARE(rig.desktop.field.value, "HelloHi.");
    }

    void aPlainSelectionKeepsAShownWarning() {
        Rig rig;
        const QString longText(20001, QLatin1Char('a'));
        rig.desktop.field.set(longText);
        rig.desktop.field.select(longText);
        rig.account.envelope = clarifyEnvelope("new", "Which part?", "target");
        rig.say("shorten this");
        QVERIFY(rig.settled());
        const QString warning =
            QStringLiteral("that selection is too long — i'll use the first part and keep the result here");
        QCOMPARE(rig.kivi.box().value("banner").toString(), warning);

        rig.desktop.field.set("Hello");
        rig.desktop.field.select("Hello");
        rig.account.envelope = clarifyEnvelope("continue", "Anything else?", "details");
        rig.kivi.answer("the greeting");
        QVERIFY(rig.settled());
        QCOMPARE(rig.kivi.box().value("banner").toString(), warning);
    }

    void theBoxNamesTheAppItIsAbout() {
        Rig rig;
        QCOMPARE(rig.kivi.box().value("appName").toString(), "");
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QCOMPARE(rig.kivi.box().value("appName").toString(), "TextEditor");
    }

    void typingIntoAnEmptyFieldBeforeSendingKeepsTheAnswer() {
        Rig rig;
        rig.kivi.setScreenContext(true);
        rig.desktop.field.wire = {{"app_pid", 42}, {"role", "AXTextArea"}};
        rig.desktop.screen.hasFocusedField = true;
        rig.desktop.screen.focusedField.appPid = 42;
        rig.desktop.screen.focusedField.role = "AXTextArea";
        rig.desktop.screen.focusedField.value = "typed meanwhile";
        rig.say("say hello");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "orb_text");
    }

    void aQuestionAboutWhichTextDoesNotReachForTheLastDictation() {
        Rig rig;
        rig.account.envelope = clarifyEnvelope("new", "Which text?", "target");
        rig.say("fix it");
        QVERIFY(rig.settled());
        rig.desktop.field.set("See you at five.");
        rig.kivi.dictationDelivered(*rig.desktop.window, "see you at five", "See you at five.");
        QTest::qWait(10);
        rig.kivi.keyDown();
        QCOMPARE(rig.kivi.hint(), "answer kivi");
        QTest::qWait(10);
        QCOMPARE(rig.desktop.field.selection(), "");
    }

    void aSilentCodeEditorIsAskedAgain() {
        Rig rig;
        rig.desktop.focus("code");
        rig.desktop.field.set("int x;");
        rig.desktop.field.select("x");
        rig.desktop.silentReads = 1;
        rig.say("rename it");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "x");
    }

    void aBrowserCopyThatIsNotInTheComposerIsNotASelection() {
        Rig rig;
        rig.desktop.focus("firefox");
        rig.desktop.field.set("Dear Sam, ");
        rig.desktop.copyable = "text from elsewhere on the page";
        rig.say("say hello");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "focused_destination");
    }

    void anEmptyGoogleDocIsStillAskedForItsSelection() {
        Rig rig;
        rig.desktop.focus("google-chrome");
        rig.desktop.window->title = "Untitled document - Google Docs - Google Chrome";
        rig.desktop.copyable = "hidden selection";
        rig.say("shorten it");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "hidden selection");
    }

    void aSensitiveWindowIsNeverReadCopiedOrTypedInto() {
        Rig rig;
        rig.desktop.focus("org.keepassxc.KeePassXC");
        rig.desktop.field.set("hunter2");
        rig.desktop.field.select("hunter2");
        rig.account.envelope = authorEnvelope("new", "A passphrase", "insert_at_caret");
        rig.say("write a passphrase");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("text").toString(), "");
        QCOMPARE(rig.desktop.probes, 0);
        QVERIFY(rig.desktop.delivered.isEmpty());
        QCOMPARE(rig.text("receipt"), "Not pasted");
    }

    void anUnconfirmedPasteOpensTheBoxAndDoesNotSayUpdated() {
        Rig rig;
        rig.desktop.swallowPaste = true;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_VERIFY(rig.open());
        QCOMPARE(rig.text("receipt"), "Not pasted");
        QVERIFY(rig.kivi.hint() != "updated");
    }

    void undoNeedsTheOriginalBackInTheSameField() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.text("button"), "Undo");
        rig.desktop.pastedInto = "another-field";
        rig.kivi.undo();
        QTRY_COMPARE(rig.text("button"), "Copy original");
    }

    void cancellingDuringAnUndoOffersTheOriginal() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.text("button"), "Undo");
        rig.kivi.undo();
        rig.kivi.cancel();
        QCOMPARE(rig.text("button"), "Copy original");
    }

    void aSpokenAnswerThatFailsKeepsTheQuestion() {
        Rig rig;
        rig.account.envelope = clarifyEnvelope("new", "Who is it to?");
        rig.say("write an invite");
        QVERIFY(rig.settled());
        rig.account.status = 500;
        rig.say("Sam");
        QVERIFY(rig.settled());
        QCOMPARE(rig.text("error"), "Couldn’t send your answer. The question is still here.");
    }

    void aSelectionWhoseFieldIsNoLongerNamedIsNotTypedOver() {
        Rig rig;
        rig.desktop.field.set("Hello big world");
        rig.desktop.copyable = "big";
        rig.account.envelope = authorEnvelope("new", "small", "insert_at_caret");
        rig.say("another word");
        QTRY_COMPARE(rig.account.bodies.size(), 1);
        rig.desktop.field.id.clear();
        QVERIFY(rig.settled());
        QTest::qWait(20);
        QVERIFY(rig.desktop.delivered.isEmpty());
    }

    void anUndoOfferGoesWhenADictationStarts() {
        Rig rig;
        rig.rewriteSelection();
        QVERIFY(rig.settled());
        QTRY_COMPARE(rig.text("button"), "Undo");
        rig.kivi.dictationStarted();
        QVERIFY(rig.text("button").isEmpty());
    }

    void aSlowBoxEditSaysTheEditFailed() {
        Rig rig;
        rig.kivi.showKeptText("Hello there", {});
        rig.account.silent = true;
        rig.kivi.askToEdit("shorter");
        QVERIFY(rig.settled());
        QCOMPARE(rig.kivi.box().value("banner").toString(), "edit failed — try again");
        QVERIFY(rig.text("error").isEmpty());
    }

    void holdingSendsOnReleaseAndATapWaitsForASecondTap() {
        Rig rig;
        QSignalSpy finished(&rig.kivi, &Controller::listenFinished);
        rig.kivi.keyDown();
        QTest::qWait(60);
        rig.kivi.keyUp();
        QCOMPARE(finished.count(), 1);
        rig.kivi.cancel();

        rig.kivi.keyDown();
        rig.kivi.keyUp();
        QCOMPARE(finished.count(), 1);
        QVERIFY(rig.kivi.isListening());
        rig.kivi.keyDown();
        QCOMPARE(finished.count(), 2);
    }

    void listeningMarksAKeptAnswerBusy() {
        Rig rig;
        rig.kivi.showKeptText("Paris.", {});
        QCOMPARE(rig.kivi.box().value("editText").toString(), "Paris.");
        QCOMPARE(rig.kivi.box().value("kiviBusy").toBool(), false);
        rig.kivi.keyDown();
        QVERIFY(rig.kivi.isListening());
        QCOMPARE(rig.kivi.box().value("busy").toBool(), false);
        QCOMPARE(rig.kivi.box().value("kiviBusy").toBool(), true);
        QCOMPARE(rig.kivi.box().value("editText").toString(), "Paris.");
        rig.kivi.cancel();
    }

    void askingKiviToEditItsTextUsesThePlainEditRequest() {
        Rig rig;
        rig.kivi.showKeptText("Hello there", {});
        rig.account.edited = "Hi";
        rig.kivi.askToEdit("shorter");
        QVERIFY(rig.settled());
        QCOMPARE(rig.account.bodies.constFirst().value("edit_request_text").toString(), "shorter");
        QCOMPARE(rig.kivi.box().value("copyText").toString(), "Hi");
    }
};

QTEST_GUILESS_MAIN(HeyKiviControllerTests)
#include "heykivi_controller_tests.moc"
