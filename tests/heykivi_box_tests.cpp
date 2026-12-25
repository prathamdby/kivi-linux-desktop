// The answer box draws what Hey Kivi hands it and reports what the person asks for.

#include <QAccessible>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariant>
#include <QtTest>

#include "take/heykivi/presentation.h"
#include "ui/theme.h"

using namespace kivi::take::heykivi;
using kivi::ui::Theme;

namespace {

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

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
            {"expanded", presentation.expanded},
            {"count", eventCount(conversation)},
            {"selected", eventCount(conversation) - 1},
            {"canExpand", true},
            {"followUp", true},
            {"copyText", outputText(conversation, eventCount(conversation) - 1)}};
}

QVariantMap plainBox(const QString &text) {
    return {{"open", true},
            {"sections", QVariantList{QVariantMap{{"role", "answer"}, {"text", text}}}},
            {"count", 0},
            {"canExpand", false},
            {"editText", text},
            {"copyText", text}};
}

Conversation twoAnswers() {
    Conversation conversation = oneAnswer("Paris.");
    Turn second;
    second.turnId = "turn-2";
    second.instruction = "and the second city";
    second.text = "Lyon.";
    conversation.turns.append(second);
    conversation.totalTurns = 2;
    return conversation;
}

QString accessibleText(QQuickItem *target, QAccessible::Text kind) {
    QAccessibleInterface *iface = target ? QAccessible::queryAccessibleInterface(target) : nullptr;
    return iface ? iface->text(kind) : QString();
}

struct Box {
    QTemporaryDir dir;
    Theme theme{dir.path() + "/theme", nullptr};
    QQuickView view;

    bool show(const QVariantMap &box) {
        view.rootContext()->setContextProperty("theme", &theme);
        view.setResizeMode(QQuickView::SizeViewToRootObject);
        view.setSource(QUrl("qrc:/heykivi/AnswerBox.qml"));
        if (!view.rootObject()) {
            for (const QQmlError &error : view.errors())
                qWarning() << error.toString();
            return false;
        }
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
    bool doubleClick(const QString &name) {
        if (!QTest::qWaitFor([this, name] { return find(name) && find(name)->isVisible() && find(name)->width() > 0; }))
            return false;
        const auto centre = [this, name] {
            QQuickItem *target = find(name);
            return target->mapToScene({target->width() / 2, target->height() / 2}).toPoint();
        };
        if (!QTest::qWaitFor([this, centre] { return QRect({}, view.size()).contains(centre()); }))
            return false;
        QTest::mouseDClick(&view, Qt::LeftButton, {}, centre());
        return true;
    }
    QQuickItem *anywhere(const QString &name) {
        if (QQuickItem *found = find(name))
            return found;
        return item(view.contentItem(), name);
    }
    QPoint centreOf(const QString &name) {
        QQuickItem *target = find(name);
        return target->mapToScene({target->width() / 2, target->height() / 2}).toPoint();
    }
};

QRectF endOf(QQuickItem *text) {
    QRectF rect;
    const int length = text->property("length").toInt();
    QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, rect), Q_ARG(int, qMax(0, length - 1)));
    return rect;
}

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

    void aLinkedAnswerKeepsItsLinesAndSpaces() {
        const QString linked = "See [docs](https://example.com/docs).\nNext  line";
        const QString flat = "See [docs](https://example.com/docs). Next  line";
        const QString tight = "See [docs](https://example.com/docs).\nNext line";
        Box lines;
        Box oneLine;
        Box oneSpace;
        QVERIFY(lines.show(boxOf(oneAnswer(linked))));
        QVERIFY(oneLine.show(boxOf(oneAnswer(flat))));
        QVERIFY(oneSpace.show(boxOf(oneAnswer(tight))));
        QQuickItem *tall = lines.find("answerText");
        QQuickItem *shortText = oneLine.find("answerText");
        QQuickItem *narrow = oneSpace.find("answerText");
        QTRY_VERIFY(tall->property("text").toString().contains("<a href"));
        QTRY_VERIFY(tall->height() > shortText->height() + 8);
        QTRY_VERIFY(endOf(tall).x() > endOf(narrow).x() + 2);
    }

    void theBoxKeepsAnEightPointCorner() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QCOMPARE(box.theme.radius(), 0);
        QCOMPARE(box.view.rootObject()->property("radius").toInt(), 8);
        QQuickItem *followUp = box.find("followUpButton")->property("background").value<QQuickItem *>();
        QVERIFY(followUp);
        QCOMPARE(followUp->property("radius").toInt(), 8);
        QQuickItem *field = box.find("answerField")->property("background").value<QQuickItem *>();
        QVERIFY(field);
        QCOMPARE(field->property("radius").toInt(), 8);
    }

    void theBoxHintsHaveEightCorners() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QQuickItem *close = box.find("closeButton");
        QVERIFY(close);
        QObject *tip = close->findChild<QObject *>("hintTip");
        QVERIFY(tip);
        QCOMPARE(tip->property("background").value<QQuickItem *>()->property("radius").toDouble(), 8.0);
    }

    void theHeaderButtonsKeepTheirCorners() {
        Box box;
        QVERIFY(box.show(boxOf(twoAnswers())));
        const auto radius = [&box](const QString &name) {
            return box.find(name)->property("background").value<QQuickItem *>()->property("radius").toDouble();
        };
        QQuickItem *copy = box.find("copyButton");
        QVERIFY(copy);
        QCOMPARE(radius("copyButton"), copy->height() / 2.0);
        for (const QString &name : {QStringLiteral("expandButton"), QStringLiteral("closeButton")}) {
            QQuickItem *circle = box.find(name);
            QVERIFY(circle);
            QTRY_COMPARE(circle->width(), circle->height());
            QCOMPARE(radius(name), circle->height() / 2.0);
        }
        QCOMPARE(radius("previousResult"), 4.0);
        QCOMPARE(radius("nextResult"), 4.0);
    }

    void theResultMarkIsACircle() {
        Box box;
        QVERIFY(box.show(boxOf(twoAnswers())));
        QQuickItem *mark = box.find("resultMark");
        QVERIFY(mark);
        QCOMPARE(mark->property("radius").toDouble(), mark->width() / 2.0);
        QCOMPARE(box.view.rootObject()->property("radius").toInt(), 8);
    }

    void aButtonBackgroundFillsItsHeight() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QQuickItem *button = box.find("followUpButton");
        QVERIFY(button);
        QQuickItem *background = button->property("background").value<QQuickItem *>();
        QVERIFY(background);
        QTRY_COMPARE(background->height(), button->height());
        QVERIFY2(background->height() >= 26.0, qPrintable(QString::number(background->height())));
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

    void escapeDoesNotCloseASettledBox() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QCOMPARE(closed.count(), 0);
    }

    void aDifferentQuestionClearsTheDraft() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QVERIFY(box.click("answerField"));
        QTest::keyClick(&box.view, 'S');
        Conversation other = oneQuestion();
        other.turns[0].stepId = "step-other";
        other.turns[0].clarifications[0].stepId = "step-other";
        other.pendingStepId = "step-other";
        other.turns[0].clarifications[0].question = "Which office?";
        QSignalSpy answers(box.view.rootObject(), SIGNAL(answerSubmitted(QString)));
        box.view.rootObject()->setProperty("box", boxOf(other));
        QTRY_VERIFY(box.find("answerField"));
        QTRY_COMPARE(box.find("answerField")->property("text").toString(), "");
        QTest::keyClick(&box.view, Qt::Key_Return);
        QCOMPARE(answers.count(), 0);
    }

    void anInstructionDoesNotSaveTheBoxText() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QSignalSpy committed(box.view.rootObject(), SIGNAL(textCommitted(QString)));
        QSignalSpy edited(box.view.rootObject(), SIGNAL(editRequested(QString)));
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.find("boxEditor")->isVisible());
        QQuickItem *editor = box.find("boxEditor");
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("text").toString().size());
        QTest::keyClick(&box.view, 'X');
        QTRY_VERIFY(editor->property("text").toString() != "Paris.");
        QVERIFY(box.click("instructionField"));
        for (const QChar letter : QStringLiteral("shorter"))
            QTest::keyClick(&box.view, letter.toLatin1());
        QTest::keyClick(&box.view, Qt::Key_Return);
        QCOMPARE(committed.count(), 0);
        QCOMPARE(edited.count(), 1);
        QCOMPARE(edited.constFirst().constFirst().toString(), "shorter");
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void anotherWindowCommitsTheEdit() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QSignalSpy committed(box.view.rootObject(), SIGNAL(textCommitted(QString)));
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.view.rootObject()->property("editing").toBool());
        QQuickItem *editor = box.find("boxEditor");
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("text").toString().size());
        QTest::keyClick(&box.view, 'X');
        QTRY_COMPARE(editor->property("text").toString(), "Paris.X");
        QQuickView other;
        other.resize(200, 200);
        other.show();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        QTRY_COMPARE(committed.count(), 1);
        QCOMPARE(committed.constFirst().constFirst().toString(), "Paris.X");
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void clickingAwayCommitsTheEdit() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QSignalSpy committed(box.view.rootObject(), SIGNAL(textCommitted(QString)));
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.find("editorAway")->isVisible());
        QQuickItem *editor = box.find("boxEditor");
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("text").toString().size());
        QTest::keyClick(&box.view, 'X');
        QTRY_COMPARE(editor->property("text").toString(), "Paris.X");
        QVERIFY(box.click("editorAway"));
        QCOMPARE(committed.count(), 1);
        QCOMPARE(committed.constFirst().constFirst().toString(), "Paris.X");
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void theTextFieldsKeepTheirHeight() {
        Box asked;
        QVERIFY(asked.show(boxOf(oneQuestion())));
        QTRY_VERIFY(asked.find("answerField"));
        QTRY_VERIFY(asked.find("answerField")->height() >= 32.0);

        Box edited;
        QVERIFY(edited.show(plainBox("Paris.")));
        QVERIFY(edited.doubleClick("answerText"));
        QTRY_VERIFY(edited.view.rootObject()->property("editing").toBool());
        QTRY_VERIFY(edited.find("boxEditor")->height() >= 32.0);
        QTRY_VERIFY(edited.find("instructionField")->height() >= 32.0);
    }

    void escapeDiscardsAnEdit() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QSignalSpy committed(box.view.rootObject(), SIGNAL(textCommitted(QString)));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.view.rootObject()->property("editing").toBool());
        QQuickItem *editor = box.find("boxEditor");
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("text").toString().size());
        QTest::keyClick(&box.view, 'X');
        QTRY_COMPARE(editor->property("text").toString(), "Paris.X");
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QCOMPARE(committed.count(), 0);
        QCOMPARE(closed.count(), 0);
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void aChangedAnswerLeavesTheEditorOpen() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.view.rootObject()->property("editing").toBool());
        QQuickItem *editor = box.find("boxEditor");
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("text").toString().size());
        QTest::keyClick(&box.view, 'X');
        QTRY_COMPARE(editor->property("text").toString(), "Paris.X");
        box.view.rootObject()->setProperty("box", plainBox("Lyon."));
        QVERIFY(box.view.rootObject()->property("editing").toBool());
        QCOMPARE(editor->property("text").toString(), "Paris.X");
    }

    void aTypedAnswerUsesTheFieldWording() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QTRY_COMPARE(box.find("answerField")->property("placeholderText").toString(), "Reply…");
        QTRY_COMPARE(box.find("answerHint")->property("text").toString(), "Enter to send · or answer by voice");
        box.find("answerField")->setProperty("text", QString(20001, QLatin1Char('a')));
        QTRY_COMPARE(box.find("answerField")->property("text").toString().size(), 20000);
        QCOMPARE(accessibleText(box.find("answerField"), QAccessible::Name), "Answer Kivi's clarification");
    }

    void escapeClosesAQuestionWithoutSending() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QVERIFY(box.click("answerField"));
        QTest::keyClick(&box.view, 'S');
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QSignalSpy answers(box.view.rootObject(), SIGNAL(answerSubmitted(QString)));
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QCOMPARE(closed.count(), 1);
        QCOMPARE(answers.count(), 0);
        QTRY_VERIFY(!box.find("answerField")->hasActiveFocus());
        QVERIFY(!box.view.rootObject()->property("typing").toBool());
        QCOMPARE(box.find("answerField")->property("text").toString(), "S");
    }

    void escapeClosesAQuestionNobodyIsTypingIn() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QTRY_VERIFY(box.find("answerField"));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QCOMPARE(closed.count(), 1);
    }

    void composingDoesNotSendTheAnswer() {
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QVERIFY(box.click("answerField"));
        QTest::keyClick(&box.view, 'S');
        QSignalSpy answers(box.view.rootObject(), SIGNAL(answerSubmitted(QString)));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QInputMethodEvent preedit(QStringLiteral("ka"), {});
        QCoreApplication::sendEvent(QGuiApplication::focusObject(), &preedit);
        QTRY_VERIFY(box.find("answerField")->property("inputMethodComposing").toBool());
        QTest::keyClick(&box.view, Qt::Key_Return);
        QCOMPARE(answers.count(), 0);
        QTest::keyClick(&box.view, Qt::Key_Escape);
        QCOMPARE(closed.count(), 0);
        QCOMPARE(answers.count(), 0);
        QTRY_VERIFY(box.find("answerField")->hasActiveFocus());
        QVERIFY(box.find("answerField")->property("text").toString().startsWith("S"));
    }

    void theHeaderNamesTheAppAndTheCopy() {
        Box box;
        QVariantMap map = boxOf(oneAnswer("Paris."));
        map.insert("appName", "Text Editor");
        QVERIFY(box.show(map));
        QTRY_COMPARE(box.find("appName")->property("text").toString(), "Text Editor");
        QVERIFY(box.find("appName")->isVisible());
        QCOMPARE(box.find("copyButton")->property("text").toString(), "Copy");
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QSignalSpy closed(box.view.rootObject(), SIGNAL(closeRequested()));
        QVERIFY(box.click("copyButton"));
        QCOMPARE(copied.count(), 1);
        QCOMPARE(box.find("copyButton")->property("text").toString(), "Copied");
        QTRY_COMPARE_WITH_TIMEOUT(box.find("copyButton")->property("text").toString(), "Copy", 2000);
        QVERIFY(box.click("closeButton"));
        QCOMPARE(closed.count(), 1);
        map.remove("appName");
        box.view.rootObject()->setProperty("box", map);
        QTRY_VERIFY(!box.find("appName")->isVisible());
    }

    void aCollapsedAnswerDoesNotCopyOnTap() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QVERIFY(box.click("answerText"));
        QCOMPARE(copied.count(), 0);
    }

    void anExpandedAnswerCopiesOnTap() {
        Presentation presentation;
        presentation.expanded = true;
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."), presentation)));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QVERIFY(box.click("answerText"));
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.constFirst().constFirst().toString(), "Paris.");
    }

    void aConversationDoubleClickDoesNotEdit() {
        Box box;
        QVariantMap map = boxOf(oneAnswer("Paris."));
        map.insert("editText", "Paris.");
        QVERIFY(box.show(map));
        QVERIFY(box.doubleClick("answerText"));
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void aKeptAnswerDoesNotEditWhileKiviIsBusy() {
        QVariantMap map = plainBox("Paris.");
        map.insert("kiviBusy", true);
        Box box;
        QVERIFY(box.show(map));
        QVERIFY(box.doubleClick("answerText"));
        QVERIFY(!box.view.rootObject()->property("editing").toBool());
    }

    void aPlainBoxClickCopiesAndADoubleClickEdits() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QVERIFY(box.click("answerText"));
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.constFirst().constFirst().toString(), "Paris.");
        QVERIFY(box.doubleClick("answerText"));
        QTRY_VERIFY(box.view.rootObject()->property("editing").toBool());
        QVERIFY(box.find("boxEditor")->isVisible());
    }

    void aLinkOpensAndDoesNotCopy() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("See [docs](https://example.com/docs)."))));
        QQuickItem *text = box.find("answerText");
        QVERIFY(text);
        QTRY_VERIFY(text->property("text").toString().contains("<a href"));
        QPoint link;
        bool found = false;
        for (int x = 2; x < int(text->width()) && !found; x += 4) {
            QString url;
            if (!QMetaObject::invokeMethod(text, "linkAt", Q_RETURN_ARG(QString, url), Q_ARG(double, double(x)),
                                            Q_ARG(double, text->height() / 2.0)))
                break;
            if (!url.startsWith("http"))
                continue;
            link = text->mapToScene({qreal(x), text->height() / 2}).toPoint();
            found = true;
        }
        QVERIFY2(found, qPrintable(text->property("text").toString()));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QTest::mouseClick(&box.view, Qt::LeftButton, {}, link);
        QCOMPARE(copied.count(), 0);
        QTRY_COMPARE(box.view.rootObject()->property("openedLink").toString(), "https://example.com/docs");
        box.view.rootObject()->setProperty("box", boxOf(oneAnswer("See [local](file:///etc/passwd) and [run](javascript:alert(1)).")));
        QTRY_VERIFY(box.find("answerText"));
        const QString shown = box.find("answerText")->property("text").toString();
        QVERIFY(!shown.contains("href=\"file:"));
        QVERIFY(!shown.contains("href=\"javascript:"));
        QMetaObject::invokeMethod(box.view.rootObject(), "openLink", Q_ARG(QVariant, QStringLiteral("file:///etc/passwd")));
        QMetaObject::invokeMethod(box.view.rootObject(), "openLink", Q_ARG(QVariant, QStringLiteral("javascript:alert(1)")));
        QCOMPARE(box.view.rootObject()->property("openedLink").toString(), "https://example.com/docs");
    }

    void aSelectionOffersCopySelection() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("Paris."))));
        QQuickItem *text = box.find("answerText");
        QVERIFY(text);
        QVERIFY(QMetaObject::invokeMethod(text, "select", Q_ARG(int, 0), Q_ARG(int, 5)));
        QTRY_VERIFY(box.anywhere("copySelection"));
        QSignalSpy copied(box.view.rootObject(), SIGNAL(copyRequested(QString)));
        QVERIFY(box.anywhere("copySelection")->isVisible());
        QObject *menu = box.view.rootObject()->findChild<QObject *>("selectionMenu");
        QVERIFY(menu);
        QCOMPARE(menu->property("background").value<QQuickItem *>()->property("radius").toDouble(), 14.0);
        QQuickItem *fill = box.anywhere("copySelection")->property("background").value<QQuickItem *>();
        QVERIFY(fill);
        QCOMPARE(fill->property("radius").toDouble(), 10.0);
        const QPoint centre = box.anywhere("copySelection")
                                  ->mapToScene({box.anywhere("copySelection")->width() / 2,
                                                box.anywhere("copySelection")->height() / 2})
                                  .toPoint();
        QTest::mouseClick(&box.view, Qt::LeftButton, {}, centre);
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.constFirst().constFirst().toString(), "Paris");
    }

    void undoIsQuietWhileBusy() {
        Presentation presentation;
        presentation.undo = {UndoOffer::Ready, "turn-1", "Text Editor", {}};
        presentation.busy = true;
        const QVariantList rows = sections(oneAnswer("small"), presentation);
        const QVariantMap button = rows.last().toMap();
        QCOMPARE(button.value("text").toString(), "Undo");
        QCOMPARE(button.value("action").toString(), "");
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("small"), presentation)));
        QSignalSpy undo(box.view.rootObject(), SIGNAL(undoRequested()));
        QSignalSpy original(box.view.rootObject(), SIGNAL(copyOriginalRequested()));
        QVERIFY(box.click("undoButton"));
        QCOMPARE(undo.count(), 0);
        QCOMPARE(original.count(), 0);
    }

    void copyOriginalStaysClickableWhileBusy() {
        Presentation presentation;
        presentation.undo = {UndoOffer::LeftAlone, "turn-1", "Text Editor", "The text changed since."};
        presentation.busy = true;
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer("small"), presentation)));
        QSignalSpy original(box.view.rootObject(), SIGNAL(copyOriginalRequested()));
        QVERIFY(box.click("copyOriginalButton"));
        QCOMPARE(original.count(), 1);
    }

    void arrowsPageWhileThePointerIsOverTheBox() {
        Box box;
        QVERIFY(box.show(boxOf(twoAnswers())));
        QSignalSpy pages(box.view.rootObject(), SIGNAL(eventSelected(int)));
        QVERIFY(box.find("thread"));
        QTest::mouseMove(&box.view, box.centreOf("thread"));
        QTest::keyClick(&box.view, Qt::Key_Left);
        QCOMPARE(pages.count(), 1);
        QCOMPARE(pages.constFirst().constFirst().toInt(), 0);
        pages.clear();
        box.view.rootObject()->setProperty("box", boxOf(oneAnswer("Paris.")));
        QTest::keyClick(&box.view, Qt::Key_Right);
        QCOMPARE(pages.count(), 0);
    }

    void arrowsDoNotPageOverAHeaderButton() {
        Box box;
        QVERIFY(box.show(boxOf(twoAnswers())));
        QSignalSpy pages(box.view.rootObject(), SIGNAL(eventSelected(int)));
        for (const char *button : {"copyButton", "closeButton"}) {
            QVERIFY(box.find(button));
            QTest::mouseMove(&box.view, box.centreOf(button));
            QTest::keyClick(&box.view, Qt::Key_Left);
            QCOMPARE(pages.count(), 0);
        }
    }

    void thePagerStaysWhenExpanded() {
        Presentation presentation;
        presentation.expanded = true;
        Box box;
        QVERIFY(box.show(boxOf(twoAnswers(), presentation)));
        QVERIFY(box.view.rootObject()->property("bigger").toBool());
        QTRY_VERIFY(box.find("previousResult")->isVisible());
        QTRY_VERIFY(box.find("nextResult")->isVisible());
        QTRY_VERIFY(box.find("resultDot0")->isVisible());
        QCOMPARE(accessibleText(box.find("previousResult"), QAccessible::Name), "previous result");
        QCOMPARE(accessibleText(box.find("nextResult"), QAccessible::Name), "next result");
        QCOMPARE(accessibleText(box.find("resultDot1"), QAccessible::Name), "result 2 of 2, selected");
        QCOMPARE(accessibleText(box.find("previousResult"), QAccessible::Description),
                 "use left arrow and right arrow to browse");
    }

    void scrollingUpKeepsThePlace() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer(QString("A long line of the answer.\n").repeated(80)))));
        QQuickItem *thread = box.find("thread");
        QTRY_VERIFY(thread->property("contentHeight").toDouble() > thread->height() + 40);
        thread->setProperty("contentY", 0);
        box.view.rootObject()->setProperty("box", boxOf(oneAnswer(QString("A long line of the answer.\n").repeated(120))));
        QTRY_VERIFY(thread->property("contentHeight").toDouble() > thread->height() + 80);
        QVERIFY(thread->property("contentY").toDouble() < 18);
    }

    void theBottomFollowsNewText() {
        Box box;
        QVERIFY(box.show(boxOf(oneAnswer(QString("A long line of the answer.\n").repeated(80)))));
        QQuickItem *thread = box.find("thread");
        QTRY_VERIFY(thread->property("contentHeight").toDouble() > thread->height() + 40);
        const double before = thread->property("contentHeight").toDouble();
        const double bottom = before - thread->height();
        QTRY_VERIFY(thread->property("contentY").toDouble() > bottom - 18);
        box.view.rootObject()->setProperty("box", boxOf(oneAnswer(QString("A long line of the answer.\n").repeated(120))));
        QTRY_VERIFY(thread->property("contentHeight").toDouble() > before + 20);
        const double grown = thread->property("contentHeight").toDouble() - thread->height();
        QTRY_VERIFY(thread->property("contentY").toDouble() > grown - 18);
    }

    void notPastedReasonIsATooltip() {
        Conversation conversation = oneAnswer("Paris.");
        conversation.turns[0].notPasted = "The window moved.";
        const QVariantList rows = sections(conversation, {});
        const QVariantMap receipt = rows.last().toMap();
        QCOMPARE(receipt.value("role").toString(), "receipt");
        QCOMPARE(receipt.value("text").toString(), "Not pasted");
        QCOMPARE(receipt.value("detail").toString(), "");
        QCOMPARE(receipt.value("tooltip").toString(), "The window moved.");
        Box box;
        QVERIFY(box.show(boxOf(conversation)));
        QQuickItem *shown = box.find("section-receipt");
        QCOMPARE(shown->property("tooltip").toString(), "The window moved.");
        QCOMPARE(item(shown, "sectionDetail")->property("text").toString(), "");
        QTest::mouseMove(&box.view, shown->mapToScene({shown->width() / 2, shown->height() / 2}).toPoint());
        QTRY_VERIFY(shown->property("tipShown").toBool());
    }

    void aQuestionKeepsItsReasonAsATooltip() {
        const QVariantList rows = sections(oneQuestion(), {});
        QCOMPARE(rows.first().toMap().value("tooltip").toString(), "Kivi asked before writing");
        QCOMPARE(rows.first().toMap().value("detail").toString(), "");
        Box box;
        QVERIFY(box.show(boxOf(oneQuestion())));
        QQuickItem *question = box.find("section-question");
        QCOMPARE(question->property("tooltip").toString(), "Kivi asked before writing");
        QCOMPARE(item(question, "sectionDetail")->property("text").toString(), "");
    }

    void theEditorHasNoName() {
        Box box;
        QVERIFY(box.show(plainBox("Paris.")));
        QVERIFY(box.find("boxEditor"));
        QVERIFY(accessibleText(box.find("boxEditor"), QAccessible::Name) != "Edit Kivi's text");
    }

    void aCollapsedOpeningIsNotACopyTarget() {
        Conversation conversation = oneAnswer("Paris.");
        conversation.openingShown = true;
        conversation.openingRaw = "capital";
        conversation.openingPasted = "Paris.";
        Presentation collapsed;
        collapsed.selected = 1;
        const QVariantMap hidden = sections(conversation, collapsed).constFirst().toMap();
        QCOMPARE(hidden.value("role").toString(), "answer");
        QCOMPARE(hidden.value("action").toString(), "");
        Presentation expanded;
        expanded.expanded = true;
        expanded.selected = 1;
        bool found = false;
        for (const QVariant &row : sections(conversation, expanded)) {
            const QVariantMap map = row.toMap();
            if (map.value("text").toString() == "Paris." && map.value("role").toString() == "answer") {
                QCOMPARE(map.value("action").toString(), "copy");
                found = true;
            }
        }
        QVERIFY(found);
    }
};

QTEST_MAIN(HeyKiviBoxTests)
#include "heykivi_box_tests.moc"
