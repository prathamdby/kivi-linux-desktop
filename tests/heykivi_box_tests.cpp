// The answer box draws what Hey Kivi hands it and reports what the person asks for.

#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "take/heykivi/presentation.h"
#include "ui/theme.h"

#include "support/window.h"

using namespace kivi::take::heykivi;
using support::item;

namespace {

Conversation oneAnswer(const QString &text) {
    Turn turn;
    turn.turnId = "turn-1";
    turn.instruction = "capital of France";
    turn.text = text;
    Conversation conversation;
    conversation.turns = {turn};
    conversation.totalTurns = 1;
    return conversation;
}

Conversation oneQuestion() {
    Conversation conversation = oneAnswer("Who is it to?");
    conversation.turns[0].kind = OutcomeKind::Clarify;
    conversation.turns[0].exchangeId = "exchange-1";
    conversation.turns[0].stepId = "step-q";
    conversation.turns[0].clarifications = {{"request-1", "exchange-1", "step-q", "Who is it to?", "details", {}, {}, {}}};
    conversation.pendingExchangeId = "exchange-1";
    conversation.pendingStepId = "step-q";
    return conversation;
}

QVariantMap boxOf(const Conversation &conversation, const Presentation &presentation = {}) {
    return {{"open", true},
            {"sections", sections(conversation, presentation)},
            {"count", eventCount(conversation)},
            {"selected", eventCount(conversation) - 1},
            {"canExpand", true},
            {"followUp", true},
            {"copyText", outputText(conversation, eventCount(conversation) - 1)}};
}

struct Box {
    QTemporaryDir dir;
    Theme theme{dir.path() + "/theme"};
    QQuickView view;

    bool show(const QVariantMap &box) {
        view.rootContext()->setContextProperty("theme", &theme);
        view.setResizeMode(QQuickView::SizeViewToRootObject);
        view.setSource(QUrl("qrc:/heykivi/AnswerBox.qml"));
        if (!view.rootObject())
            return false;
        view.rootObject()->setProperty("box", box);
        view.show();
        view.requestActivate();
        return QTest::qWaitForWindowActive(&view);
    }
    QQuickItem *find(const QString &name) {
        return item(view.rootObject(), name);
    }
    bool click(const QString &name) {
        if (!QTest::qWaitFor([this, name] { return find(name) && find(name)->isVisible() && find(name)->width() > 0; }))
            return false;
        const auto centre = [this, name] {
            QQuickItem *target = find(name);
            return target->mapToScene({target->width() / 2, target->height() / 2}).toPoint();
        };
        if (!QTest::qWaitFor([this, centre] { return QRect({}, view.size()).contains(centre()); }))
            return false;
        QTest::mouseClick(&view, Qt::LeftButton, {}, centre());
        return true;
    }
};

} // namespace

class HeyKiviBoxTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void aChangedSelectionOffersUndo() {
        Presentation presentation;
        presentation.undo = {UndoOffer::Ready, "turn-1", "Text Editor", {}};
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("small"), presentation)));
        QSignalSpy undo(box.view.rootObject(), SIGNAL(undoRequested()));
        QVERIFY(box.click("undoButton"));
        QCOMPARE(undo.count(), 1);
    }

    void aRefusedUndoOffersTheOriginal() {
        Presentation presentation;
        presentation.undo = {UndoOffer::LeftAlone, "turn-1", "Text Editor", "The text changed since."};
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("small"), presentation)));
        QSignalSpy copy(box.view.rootObject(), SIGNAL(copyOriginalRequested()));
        QVERIFY(box.click("copyOriginalButton"));
        QCOMPARE(copy.count(), 1);
    }

    void aQuestionIsAnsweredWithEnter() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QSignalSpy answers(box.view.rootObject(), SIGNAL(answerSubmitted(QString)));
        QVERIFY(box.click("answerField"));
        QTRY_VERIFY(box.view.rootObject()->property("typing").toBool());
        QTest::keyClick(&box.view, 'S');
        QTest::keyClick(&box.view, 'a');
        QTest::keyClick(&box.view, 'm');
        QTest::keyClick(&box.view, Qt::Key_Return);
        QCOMPARE(answers.count(), 1);
        QCOMPARE(answers.constFirst().constFirst().toString(), "Sam");
    }

    void aDraftSurvivesTheBoxBeingRedrawn() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QVERIFY(box.click("answerField"));
        QTest::keyClick(&box.view, 'S');
        box.view.rootObject()->setProperty("box", boxOf(oneQuestion()));
        QTRY_VERIFY(box.find("answerField"));
        QTRY_COMPARE(box.find("answerField")->property("text").toString(), "S");
        QTRY_VERIFY(box.find("answerField")->hasActiveFocus());
    }

    void copyAndFollowUpReportWhatIsShown() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QSignalSpy followed(box.view.rootObject(), SIGNAL(followUpRequested()));
        QVERIFY(box.click("copyButton"));
        QVERIFY(box.click("followUpButton"));
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.constFirst().constFirst().toString(), "Paris.");
        QCOMPARE(followed.count(), 1);
    }

    void aLongAnswerStaysWithinTheBox() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer(QString("A long line of the answer.\n").repeated(80)))));
        QTRY_COMPARE(box.view.rootObject()->implicitWidth(), 420.0);
        QTRY_COMPARE(box.view.rootObject()->implicitHeight(), 440.0);
    }

    void escapeCloses() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QTRY_COMPARE(closed.count(), 1);
    }
};

QTEST_MAIN(HeyKiviBoxTests)
#include "heykivi_box_tests.moc"
