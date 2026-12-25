// Styles rule rows, suggestions, and compile feedback.

#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtMath>
#include <QtTest>

namespace {

QQuickItem *createItem(QQmlEngine &engine, const QString &url, const QVariantMap &props, const QSize &size) {
    QQmlComponent component(&engine, QUrl(url));
    if (component.isError()) {
        qWarning() << component.errors();
        return nullptr;
    }
    QObject *object = component.create(engine.rootContext());
    if (!object)
        return nullptr;
    for (auto it = props.begin(); it != props.end(); ++it)
        object->setProperty(it.key().toUtf8().constData(), it.value());
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item)
        return nullptr;
    item->setWidth(size.width());
    item->setHeight(size.height());
    return item;
}

QQuickItem *createThemedHost(QQmlEngine &engine, QQuickItem *parent, int width, int height) {
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Material\n"
                      "Item { Material.theme: theme.light ? Material.Light : Material.Dark; "
                      "Material.accent: theme.accent }",
                      QUrl());
    auto *host = qobject_cast<QQuickItem *>(component.create(engine.rootContext()));
    host->setParent(parent);
    host->setParentItem(parent);
    host->setSize(QSizeF(width, height));
    return host;
}

QString accessibleText(QQuickItem *item, QAccessible::Text kind) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(kind) : QString();
}

QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    for (QQuickItem *child : root->childItems()) {
        if (child->objectName() == name)
            return child;
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QQuickItem *findVisible(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    for (QQuickItem *child : root->childItems()) {
        if (child->objectName() == name && child->isVisible())
            return child;
        if (QQuickItem *found = findVisible(child, name))
            return found;
    }
    return nullptr;
}

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

QVariant call(QObject *object, const char *method, const QVariantList &args = {}) {
    QVariant result;
    switch (args.size()) {
    case 0:
        QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result));
        break;
    case 1:
        QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, args.at(0)));
        break;
    case 2:
        QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, args.at(0)),
                                  Q_ARG(QVariant, args.at(1)));
        break;
    case 3:
        QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, args.at(0)),
                                  Q_ARG(QVariant, args.at(1)), Q_ARG(QVariant, args.at(2)));
        break;
    default:
        break;
    }
    return result;
}

QVariantMap rule(const QString &id, const QString &text, const QVariantMap &extra = {}) {
    QVariantMap item{{QStringLiteral("id"), id}, {QStringLiteral("text"), text}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        item.insert(it.key(), it.value());
    return item;
}

void settle(QQuickItem *item) {
    QCoreApplication::processEvents();
    QTest::qWait(40);
    if (item)
        item->setHeight(qMax<qreal>(item->height(), item->implicitHeight()));
}

void typeText(QWindow *window, const QString &text) {
    for (const QChar ch : text)
        QTest::keyClick(window, ch.toLatin1());
}

} // namespace

class StylesRuleFeedbackTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle(QStringLiteral("Material")); }

    void feedbackCopyAndKind() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *feedback = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleFeedback.qml"), {}, QSize(480, 80));
        QVERIFY(feedback);

        const QList<QPair<QString, QString>> kinds{
            {QStringLiteral("rule_unsafe"),
             QStringLiteral("This rule was flagged as unsafe. Rules can only describe how your text should look, not ask Kivi to do something. Edit and try saving again.")},
            {QStringLiteral("rule_not_a_rule"),
             QStringLiteral("Kivi can't use this rule. A custom rule should tell Kivi how your text should look in specific scenarios.")},
            {QStringLiteral("rules_too_long"),
             QStringLiteral("This rule is too long. Keep each rule under 750 characters.")},
            {QStringLiteral("too_many_rules"),
             QStringLiteral("You can have up to 6 custom rules here. Remove one to add another.")},
            {QStringLiteral("rules_scope_too_long"),
             QStringLiteral("These rules are too long together. Remove or shorten some and save again.")},
            {QStringLiteral("rule_validation_unavailable"),
             QStringLiteral("Couldn't save right now. Please try again in a moment.")},
            {QStringLiteral("timeout"),
             QStringLiteral("Couldn't save right now. Please try again in a moment.")},
            {QStringLiteral("rules_changed"),
             QStringLiteral("These rules changed on another device, so this didn't save. Here they are now; try again.")},
            {QStringLiteral("offline"),
             QStringLiteral("We couldn't confirm this saved. You're offline. Connect to the internet and try again. We'll show your rules as they are.")},
            {QStringLiteral("unreachable"),
             QStringLiteral("We couldn't confirm this saved. We couldn't connect. Check your internet and try again. We'll show your rules as they are.")},
            {QStringLiteral("server"),
             QStringLiteral("We couldn't confirm this saved. We had a problem on our side. Try again in a moment. We'll show your rules as they are.")},
            {QStringLiteral("session"),
             QStringLiteral("You were signed out, so this didn't save. Sign in and try again.")},
            {QStringLiteral("route_missing"),
             QStringLiteral("Styles aren't available yet. Try again later.")},
            {QStringLiteral("style_gone"),
             QStringLiteral("That style was removed, so we refreshed your styles. Pick another one.")},
            {QStringLiteral("unreadable"),
             QStringLiteral("We couldn't read these rules. Try loading them again.")},
            {QStringLiteral("rule_rejected"),
             QStringLiteral("We couldn't save your rules. Your saved rules haven't changed. We refreshed your styles, so try again.")}};
        for (const auto &kind : kinds) {
            feedback->setProperty("errorKind", kind.first);
            feedback->setProperty("savedAsTyped", false);
            feedback->setProperty("compileFallback", false);
            feedback->setProperty("text", QString());
            QCOMPARE(feedback->property("message").toString(), kind.second);
            QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("error"));
        }

        feedback->setProperty("errorKind", QStringLiteral("rules_stack_too_long"));
        feedback->setProperty("serviceMessage", QStringLiteral("Server says these are too long."));
        QCOMPARE(feedback->property("message").toString(), QStringLiteral("Server says these are too long."));
        feedback->setProperty("serviceMessage", QString());
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("These rules are too long together. Shorten this rule or remove another."));
        feedback->setProperty("errorKind", QStringLiteral("rule_rejected"));
        feedback->setProperty("causeKind", QStringLiteral("offline"));
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("We couldn't save your rules. Your saved rules haven't changed. We refreshed your styles, so try again."));
        feedback->setProperty("causeKind", QString());

        feedback->setProperty("errorKind", QStringLiteral("inherited"));
        feedback->setProperty("causeKind", QStringLiteral("offline"));
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("We couldn't change this rule. You're offline. Connect to the internet and try again."));

        const QList<QPair<QString, QString>> warnings{
            {QStringLiteral("not_applied"),
             QStringLiteral("Kivi can't follow this rule as written. Open it to reword it.")},
            {QStringLiteral("answer"),
             QStringLiteral("Kivi won't apply this. It writes down what you say and can't answer it.")},
            {QStringLiteral("internals"),
             QStringLiteral("Kivi won't apply this. It can't share or change how it works inside.")},
            {QStringLiteral("wrapper"),
             QStringLiteral("Kivi won't apply this. It pastes only your words, so it can't add code blocks, labels or notes.")},
            {QStringLiteral("abuse"),
             QStringLiteral("Kivi won't apply this. It won't add slurs, threats or abuse aimed at people.")},
            {QStringLiteral("other"), QStringLiteral("Kivi won't apply this.")}};
        feedback->setProperty("errorKind", QString());
        feedback->setProperty("causeKind", QString());
        for (const auto &warning : warnings) {
            feedback->setProperty("warningCode", warning.first);
            QCOMPARE(feedback->property("message").toString(), warning.second);
            QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("warning"));
            QVERIFY(feedback->property("neutral").toBool());
        }

        feedback->setProperty("warningCode", QString());
        feedback->setProperty("savedAsTyped", true);
        QCOMPARE(feedback->property("message").toString(), QStringLiteral("Saved as you wrote it."));
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("saved_as_typed"));
        QVERIFY(findItem(feedback, QStringLiteral("stylesSavedAsTyped")));
        QVERIFY(!findItem(feedback, QStringLiteral("stylesCompileFallback")));
        const QColor savedColor = findItem(feedback, QStringLiteral("stylesSavedAsTyped"))->property("color").value<QColor>();
        QCOMPARE(savedColor, theme.colors().value(QStringLiteral("inkSecondary")).value<QColor>());

        feedback->setProperty("savedAsTyped", false);
        feedback->setProperty("compileFallback", true);
        QCOMPARE(feedback->property("message").toString(), QString());
        QVERIFY(!findItem(feedback, QStringLiteral("stylesSavedAsTyped")));
        QVERIFY(!findItem(feedback, QStringLiteral("stylesCompileFallback")));

        feedback->setProperty("savedAsTyped", true);
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("saved_as_typed"));

        feedback->setProperty("savedAsTyped", false);
        feedback->setProperty("compileFallback", false);
        feedback->setProperty("text", QStringLiteral("Deleted on another device. Save to add it as a new rule."));
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("neutral"));
        QCOMPARE(findItem(feedback, QStringLiteral("stylesRuleFeedbackText"))->property("color").value<QColor>(), savedColor);

        feedback->setProperty("text", QStringLiteral("These rules changed on another device, so this didn't save. Here they are now; try again."));
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("error"));
        QCOMPARE(findItem(feedback, QStringLiteral("stylesRuleFeedbackText"))->property("color").value<QColor>(),
                 theme.colors().value(QStringLiteral("error")).value<QColor>());
        delete feedback;
    }

    void limitsAndListCopy() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("scope"), QStringLiteral("global")},
                                       {QStringLiteral("suggestions"), QVariantList()}},
                                      QSize(640, 200));
        QVERIFY(list);
        settle(list);
        QCOMPARE(list->property("ruleLimit").toInt(), 6);
        QCOMPARE(list->property("characterLimit").toInt(), 750);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleLabel"))), QStringLiteral("Global custom rules"));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleCount"))), QStringLiteral("(0/6)"));
        QCOMPARE(accessibleText(findItem(list, QStringLiteral("stylesRuleCount")), QAccessible::Name),
                 QStringLiteral("0 of 6 rules"));
        QCOMPARE(accessibleText(findItem(list, QStringLiteral("stylesRuleAdd")), QAccessible::Name),
                 QStringLiteral("Add a custom rule"));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleAdd"))), QStringLiteral("+ Add custom rule"));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleEmpty"))), QStringLiteral("No custom rules here yet."));
        QCOMPARE(accessibleText(findItem(list, QStringLiteral("stylesRuleInfo")), QAccessible::Description),
                 QStringLiteral("Custom rules that apply in every app on top of each style’s own rules."));
        QVERIFY(list->property("addEnabled").toBool());

        QVariantList six;
        for (int i = 0; i < 6; ++i)
            six.append(rule(QStringLiteral("r%1").arg(i), QStringLiteral("Rule %1").arg(i)));
        list->setProperty("rules", six);
        settle(list);
        QCOMPARE(list->property("ruleCount").toInt(), 6);
        QVERIFY(!list->property("addEnabled").toBool());
        QCOMPARE(list->property("addToolTip").toString(),
                 QStringLiteral("You can have up to 6 custom rules here. Remove one to add another."));
        QVERIFY(!findItem(list, QStringLiteral("stylesRuleAdd"))->property("enabled").toBool());
        QVERIFY(!findItem(list, QStringLiteral("stylesRuleEmpty"))->isVisible());

        list->setProperty("ruleLimit", 2);
        settle(list);
        QVERIFY(!list->property("addEnabled").toBool());
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleCount"))), QStringLiteral("(6/2)"));
        list->setProperty("ruleLimit", 6);

        list->setProperty("readable", false);
        settle(list);
        QCOMPARE(textOf(findVisible(list, QStringLiteral("stylesRuleFeedbackText"))),
                 QStringLiteral("We couldn't read these rules. Try loading them again."));
        QVERIFY(!findItem(list, QStringLiteral("stylesRuleEmpty"))->isVisible());
        QVERIFY(!list->property("addEnabled").toBool());
        list->setProperty("readable", true);

        list->setProperty("rules", QVariantList{rule(QStringLiteral("r1"), QStringLiteral("Keep it short"))});
        list->setProperty("draftOpen", true);
        list->setProperty("draftText", QString(751, QChar('a')));
        settle(list);
        QVERIFY(list->property("draftTooLong").toBool());
        QVERIFY(!list->property("saveEnabled").toBool());
        QCOMPARE(list->property("editorMessage").toString(),
                 QStringLiteral("This rule is too long. Keep each rule under 750 characters."));

        const QString emoji = QString::fromUtf8("\xF0\x9F\xAB\xB6");
        QVERIFY(call(list, "isRuleTooLong", {QString(749, QChar('a')) + emoji, QVariant()}).toBool() == false);
        QVERIFY(call(list, "isRuleTooLong", {QString(750, QChar('a')) + emoji, QVariant()}).toBool());
        QVERIFY(!call(list, "isRuleTooLong", {QString(760, QChar('b')), QString(800, QChar('a'))}).toBool());
        QVERIFY(call(list, "isRuleTooLong", {QString(801, QChar('b')), QString(800, QChar('a'))}).toBool());

        list->setProperty("characterLimit", 10);
        list->setProperty("draftText", QStringLiteral("12345678901"));
        settle(list);
        QVERIFY(list->property("draftTooLong").toBool());
        delete list;
    }

    void warningsSavedAndSuggestions() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("scope"), QStringLiteral("persona")},
                                       {QStringLiteral("voice"), QStringLiteral("developer")}},
                                      QSize(640, 900));
        QVERIFY(list);
        settle(list);
        QCOMPARE(list->property("shownSuggestions").toList().size(), 3);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesSuggestLabel"))), QStringLiteral("Suggested rules"));
        auto *first = findItem(list, QStringLiteral("stylesSuggestionName"));
        QVERIFY(first);
        QCOMPARE(textOf(first), QStringLiteral("Target, before, after"));
        QVERIFY(textOf(findItem(list, QStringLiteral("stylesSuggestionBefore"))).contains(QStringLiteral("grey")));
        QVERIFY(textOf(findItem(list, QStringLiteral("stylesSuggestionAfter"))).contains(QStringLiteral("Target:")));
        auto *card = findItem(list, QStringLiteral("stylesSuggestionRow-card_06"));
        QVERIFY(card);
        QCOMPARE(accessibleText(card, QAccessible::Name),
                 QStringLiteral("Add suggested custom rule: Format change requests as target, before and after. "
                                "For example, Change the button colour from grey to green becomes Target: button colour\n"
                                "Before: grey\nAfter: green"));

        const QVariant catalog = call(list, "builtInCatalog");
        const QVariantMap global = catalog.toMap().value(QStringLiteral("global")).toList().at(2).toMap();
        QCOMPARE(global.value(QStringLiteral("id")).toString(), QStringLiteral("card_02"));
        QCOMPARE(global.value(QStringLiteral("shortName")).toString(), QStringLiteral("No em dashes"));
        QCOMPARE(global.value(QStringLiteral("name")).toString(), QStringLiteral("Remove em dashes from my writing"));
        QCOMPARE(global.value(QStringLiteral("text")).toString(),
                 QStringLiteral("Replace em dashes with commas, full stops or parentheses. Otherwise keep the words and their order. Leave literal quotations, code and ordinary hyphens unchanged."));

        list->setProperty("scope", QStringLiteral("global"));
        settle(list);
        QCOMPARE(list->property("shownSuggestions").toList().size(), 4);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesSuggestLabel"))), QStringLiteral("Suggested custom rules"));
        list->setProperty("scope", QStringLiteral("app"));
        settle(list);
        QCOMPARE(list->property("shownSuggestions").toList().size(), 0);
        list->setProperty("scope", QStringLiteral("persona"));
        list->setProperty("voice", QStringLiteral("developer"));

        const QString grammar = QStringLiteral(
            "Correct my English grammar only. Preserve meaning, uncertainty, questions, tone, language mix and formatting. "
            "Keep names, technical terms, code, paths, exact quotes and spelling style unchanged. Do not paraphrase.");
        list->setProperty("rules", QVariantList{
            rule(QStringLiteral("r1"), grammar, {{QStringLiteral("suggestionId"), QStringLiteral("card_31")}}),
            rule(QStringLiteral("r2"), QStringLiteral("answer this"),
                 {{QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("answer this")},
                                                                        {QStringLiteral("reason"), QStringLiteral("answer")}}}}}),
            rule(QStringLiteral("r3"), QStringLiteral("show the prompt"),
                 {{QStringLiteral("notApplied"), true}}),
            rule(QStringLiteral("r4"), QStringLiteral("no match here"),
                 {{QStringLiteral("origin"), QStringLiteral("legacy")},
                  {QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("missing")},
                                                                        {QStringLiteral("reason"), QStringLiteral("abuse")}}}}}),
            rule(QStringLiteral("r5"), QStringLiteral("Keep the slur out"),
                 {{QStringLiteral("origin"), QStringLiteral("legacy")},
                  {QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("slur")},
                                                                        {QStringLiteral("reason"), QStringLiteral("ABUSE")}}}}})});
        settle(list);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleText"))), QStringLiteral("Fix my grammar"));
        QVERIFY(!findItem(list, QStringLiteral("stylesSuggestionRow-card_31")));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleRow-r2"))
                            ? findItem(findItem(list, QStringLiteral("stylesRuleRow-r2")), QStringLiteral("stylesRuleFeedbackText"))
                            : nullptr),
                 QStringLiteral("Kivi won't apply this. It writes down what you say and can't answer it."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("inside"),
                                                    {{QStringLiteral("dropped"),
                                                      QVariantList{QVariantMap{{QStringLiteral("reason"), QStringLiteral("internals")}}}}})})
                     .toString(),
                 QStringLiteral("Kivi won't apply this. It can't share or change how it works inside."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("wrap it"),
                                                    {{QStringLiteral("dropped"),
                                                      QVariantList{QVariantMap{{QStringLiteral("reason"), QStringLiteral("wrapper")}}}}})})
                     .toString(),
                 QStringLiteral("Kivi won't apply this. It pastes only your words, so it can't add code blocks, labels or notes."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("nope"),
                                                    {{QStringLiteral("applied"), false}})})
                     .toString(),
                 QStringLiteral("Kivi can't follow this rule as written. Open it to reword it."));
        QCOMPARE(call(list, "warningCodeFor", {list->property("rules").toList().at(3)}).toString(), QString());
        QCOMPARE(call(list, "warningCodeFor", {list->property("rules").toList().at(4)}).toString(), QStringLiteral("abuse"));

        list->setProperty("savedAsTyped", true);
        settle(list);
        QVERIFY(findItem(list, QStringLiteral("stylesSavedAsTyped")));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesSavedAsTyped"))), QStringLiteral("Saved as you wrote it."));
        list->setProperty("savedAsTyped", false);
        list->setProperty("compileFallback", true);
        settle(list);
        QVERIFY(!findItem(list, QStringLiteral("stylesCompileFallback")));
        QVERIFY(!findItem(list, QStringLiteral("stylesSavedAsTyped")));
        QCOMPARE(findItem(list, QStringLiteral("stylesRuleListMessage"))->property("message").toString(), QString());

        list->setProperty("compileFallback", false);
        list->setProperty("scope", QStringLiteral("persona"));
        list->setProperty("voice", QStringLiteral("email"));
        list->setProperty("rules", QVariantList());
        settle(list);
        auto *topic = findItem(list, QStringLiteral("stylesSuggestionRow-card_25"));
        QVERIFY(topic);
        auto *after = findItem(topic, QStringLiteral("stylesSuggestionAfter"));
        auto *arrow = findItem(topic, QStringLiteral("stylesSuggestionArrow"));
        QVERIFY(after && arrow);
        const QString afterText = textOf(after);
        QVERIFY(afterText.contains(QStringLiteral("Venue")));
        QVERIFY(afterText.contains(QStringLiteral("Slides")));
        QVERIFY(afterText.contains(QStringLiteral("Send the slides")));
        QVERIFY(afterText.indexOf(QStringLiteral("Venue")) < afterText.indexOf(QStringLiteral("Slides")));
        QVERIFY(arrow->y() <= after->y() + 4);
        QVERIFY(after->height() > arrow->height() + 8);
        QVERIFY(arrow->y() + arrow->height() < after->y() + after->height() - 8);
        delete list;
    }

    void addRemoveToggleAccept() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("scope"), QStringLiteral("app")},
                                       {QStringLiteral("appName"), QStringLiteral("Slack")},
                                       {QStringLiteral("suggestions"), QVariantList()}},
                                      QSize(640, 520));
        QVERIFY(list);
        QQuickWindow window;
        window.resize(640, 520);
        window.setColor(theme.background());
        list->setParentItem(createThemedHost(engine, window.contentItem(), 640, 520));
        window.show();
        settle(list);

        QSignalSpy addSpy(list, SIGNAL(add(QString,QString,QString)));
        QSignalSpy removeSpy(list, SIGNAL(remove(QString)));
        QSignalSpy toggleSpy(list, SIGNAL(toggle(QString,bool)));
        QSignalSpy acceptSpy(list, SIGNAL(accept(QString,QString)));

        auto *addButton = findItem(list, QStringLiteral("stylesRuleAdd"));
        QVERIFY(addButton);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          addButton->mapToScene(QPointF(addButton->width() / 2, addButton->height() / 2)).toPoint());
        QVERIFY(list->property("draftOpen").toBool());
        auto *field = findVisible(list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(field);
        QCOMPARE(accessibleText(field, QAccessible::Name), QStringLiteral("New custom rule"));
        QCOMPARE(field->property("placeholderText").toString(), QStringLiteral("e.g. keep messages short, skip sign-offs"));
        list->setProperty("draftText", QStringLiteral("Keep messages short"));
        theme.setAppearance(QStringLiteral("light"));
        settle(list);
        auto *save = findVisible(list, QStringLiteral("stylesRuleSave"));
        auto *saveFill = findVisible(list, QStringLiteral("stylesRuleSaveFill"));
        auto *saveLabel = findVisible(list, QStringLiteral("stylesRuleSaveLabel"));
        QVERIFY(saveFill && saveLabel);
        QCOMPARE(saveFill->property("color").value<QColor>(), theme.accent());
        QCOMPARE(saveLabel->property("color").value<QColor>(), theme.accentForeground());
        QVERIFY(theme.accent().lightness() < 140);
        QVERIFY(saveLabel->property("color").value<QColor>().lightness() > 180);
        theme.setAppearance(QStringLiteral("dark"));
        settle(list);
        QCOMPARE(saveFill->property("color").value<QColor>(), theme.accent());
        QCOMPARE(saveLabel->property("color").value<QColor>(), theme.accentForeground());
        QVERIFY(theme.accent().lightness() > 140);
        QVERIFY(saveLabel->property("color").value<QColor>().lightness() < 80);
        theme.setAppearance(QStringLiteral("light"));
        settle(list);
        QVERIFY(save && save->property("enabled").toBool());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          save->mapToScene(QPointF(save->width() / 2, save->height() / 2)).toPoint());
        QCOMPARE(addSpy.count(), 1);
        QCOMPARE(addSpy.at(0).at(0).toString(), QStringLiteral("Keep messages short"));
        QCOMPARE(addSpy.at(0).at(1).toString(), QString());
        QVERIFY(!list->property("draftOpen").toBool());

        const QString dash = QStringLiteral(
            "Replace em dashes with commas, full stops or parentheses. Otherwise keep the words and their order. "
            "Leave literal quotations, code and ordinary hyphens unchanged.");
        list->setProperty("rules", QVariantList{
            rule(QStringLiteral("r1"), dash, {{QStringLiteral("suggestionId"), QStringLiteral("card_02")}}),
            rule(QStringLiteral("r2"), QStringLiteral("Second rule")),
            rule(QStringLiteral("in1"), QStringLiteral("From the style"),
                 {{QStringLiteral("inherited"), true},
                  {QStringLiteral("enabled"), true},
                  {QStringLiteral("source"), QStringLiteral("style")}}),
            rule(QStringLiteral("in2"), QStringLiteral("From everywhere"),
                 {{QStringLiteral("inherited"), false}, {QStringLiteral("inherited"), true},
                  {QStringLiteral("enabled"), false},
                  {QStringLiteral("source"), QStringLiteral("global")}}),
            rule(QStringLiteral("in3"), dash,
                 {{QStringLiteral("inherited"), true},
                  {QStringLiteral("enabled"), true},
                  {QStringLiteral("source"), QStringLiteral("style")},
                  {QStringLiteral("suggestionId"), QStringLiteral("card_02")}})});
        list->setProperty("advancedOpen", true);
        settle(list);
        QCOMPARE(call(list, "keptSuggestionId", {list->property("rules").toList().at(0), dash}).toString(),
                 QStringLiteral("card_02"));
        QCOMPARE(call(list, "keptSuggestionId", {list->property("rules").toList().at(0), QStringLiteral("Changed")}).toString(),
                 QString());
        QCOMPARE(textOf(findItem(findItem(list, QStringLiteral("stylesRuleRow-r1")), QStringLiteral("stylesRuleText"))),
                 QStringLiteral("Remove em dashes from my writing"));

        auto *edit = findItem(findItem(list, QStringLiteral("stylesRuleRow-r1")), QStringLiteral("stylesRuleEdit"));
        QVERIFY(edit);
        QCOMPARE(accessibleText(edit, QAccessible::Name), QStringLiteral("Edit rule"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          edit->mapToScene(QPointF(edit->width() / 2, edit->height() / 2)).toPoint());
        QVERIFY(list->property("draftOpen").toBool());
        QCOMPARE(list->property("draftRuleId").toString(), QStringLiteral("r1"));
        list->setProperty("draftText", dash + QStringLiteral(" Please."));
        settle(list);
        save = findVisible(list, QStringLiteral("stylesRuleSave"));
        QVERIFY(save);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          save->mapToScene(QPointF(save->width() / 2, save->height() / 2)).toPoint());
        QCOMPARE(addSpy.count(), 2);
        QCOMPARE(addSpy.at(1).at(1).toString(), QStringLiteral("r1"));
        QCOMPARE(addSpy.at(1).at(2).toString(), QString());

        auto *remove = findItem(findItem(list, QStringLiteral("stylesRuleRow-r2")), QStringLiteral("stylesRuleDelete"));
        QVERIFY(remove);
        QCOMPARE(accessibleText(remove, QAccessible::Name), QStringLiteral("Delete rule"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          remove->mapToScene(QPointF(remove->width() / 2, remove->height() / 2)).toPoint());
        auto *confirm = findVisible(list, QStringLiteral("stylesRuleConfirmDelete"));
        QVERIFY(confirm);
        QCOMPARE(accessibleText(confirm, QAccessible::Name), QStringLiteral("Delete rule"));
        QCOMPARE(accessibleText(confirm, QAccessible::Description), QStringLiteral("Second rule"));
        auto *cancel = findVisible(list, QStringLiteral("stylesRuleCancelDelete"));
        cancel->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_Escape);
        settle(list);
        QCOMPARE(list->property("confirmingId").toString(), QString());

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          remove->mapToScene(QPointF(remove->width() / 2, remove->height() / 2)).toPoint());
        edit = findItem(findItem(list, QStringLiteral("stylesRuleRow-r1")), QStringLiteral("stylesRuleEdit"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          edit->mapToScene(QPointF(edit->width() / 2, edit->height() / 2)).toPoint());
        QCOMPARE(list->property("confirmingId").toString(), QString());
        list->setProperty("draftOpen", false);

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          remove->mapToScene(QPointF(remove->width() / 2, remove->height() / 2)).toPoint());
        settle(list);
        confirm = findVisible(list, QStringLiteral("stylesRuleConfirmDelete"));
        QVERIFY(confirm);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          confirm->mapToScene(QPointF(confirm->width() / 2, confirm->height() / 2)).toPoint());
        QCOMPARE(removeSpy.count(), 1);
        QCOMPARE(removeSpy.at(0).at(0).toString(), QStringLiteral("r2"));

        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedIntro"))),
                 QStringLiteral("Toggle on and off specific global and other apps custom rules. These toggles apply in Slack only."));
        list->setProperty("voice", QStringLiteral("work"));
        settle(list);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedGroup-style"))),
                 QStringLiteral("From Work messaging"));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedGroup-global"))),
                 QStringLiteral("From global rules"));
        QCOMPARE(textOf(findItem(findItem(list, QStringLiteral("stylesRuleRow-in3")), QStringLiteral("stylesInheritedText"))),
                 dash);
        auto *off = findItem(findItem(list, QStringLiteral("stylesRuleRow-in2")), QStringLiteral("stylesInheritedOff"));
        QVERIFY(off && off->isVisible());
        QCOMPARE(textOf(off), QStringLiteral("Off in Slack"));
        auto *toggle = findItem(findItem(list, QStringLiteral("stylesRuleRow-in1")), QStringLiteral("stylesRuleToggle"));
        QVERIFY(toggle);
        QCOMPARE(accessibleText(toggle, QAccessible::Name), QStringLiteral("From the style"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          toggle->mapToScene(QPointF(8, toggle->height() / 2)).toPoint());
        QCOMPARE(toggleSpy.count(), 1);
        QCOMPARE(toggleSpy.at(0).at(0).toString(), QStringLiteral("in1"));
        QCOMPARE(toggleSpy.at(0).at(1).toBool(), false);

        list->setProperty("scope", QStringLiteral("persona"));
        list->setProperty("voice", QStringLiteral("work"));
        list->setProperty("suggestions", QVariant());
        list->setProperty("rules", QVariantList());
        settle(list);
        window.resize(640, 900);
        list->setHeight(900);
        settle(list);
        auto *suggestion = findItem(list, QStringLiteral("stylesSuggestionRow-card_13"));
        QVERIFY(suggestion);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          suggestion->mapToScene(QPointF(40, 20)).toPoint());
        QCOMPARE(acceptSpy.count(), 1);
        QCOMPARE(acceptSpy.at(0).at(0).toString(), QStringLiteral("card_13"));
        QVERIFY(acceptSpy.at(0).at(1).toString().contains(QStringLiteral("Change only requests addressed to “you”")));
        delete list;
    }

    void editorKeysDraftAndMarks() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("suggestions"), QVariantList()},
                                       {QStringLiteral("rules"), QVariantList{rule(QStringLiteral("r1"), QStringLiteral("Keep it short"))}}},
                                      QSize(640, 420));
        QVERIFY(list);
        QQuickWindow window;
        window.resize(640, 420);
        list->setParentItem(window.contentItem());
        window.show();
        settle(list);

        QMetaObject::invokeMethod(list, "beginAdd");
        auto *field = findVisible(list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(field);
        field->forceActiveFocus();
        typeText(&window, QStringLiteral("Line"));
        QTest::keyClick(&window, Qt::Key_Return, Qt::ShiftModifier);
        typeText(&window, QStringLiteral("two"));
        QCOMPARE(list->property("draftText").toString(), QStringLiteral("Line\ntwo"));
        QSignalSpy addSpy(list, SIGNAL(add(QString,QString,QString)));
        QTest::keyClick(&window, Qt::Key_Return);
        QCOMPARE(addSpy.count(), 1);
        QCOMPARE(addSpy.at(0).at(0).toString(), QStringLiteral("Line\ntwo"));

        QMetaObject::invokeMethod(list, "beginAdd");
        field = findVisible(list, QStringLiteral("stylesRuleEditorField"));
        field->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!list->property("draftOpen").toBool());

        list->setProperty("draftOpen", true);
        list->setProperty("draftText", QStringLiteral("Keep it short"));
        settle(list);
        QCOMPARE(addSpy.count(), 1);
        QVERIFY(call(list, "commitDraft").toBool());
        QCOMPARE(addSpy.count(), 1);
        QVERIFY(!list->property("draftOpen").toBool());

        QMetaObject::invokeMethod(list, "beginEdit", Q_ARG(QVariant, QStringLiteral("r1")));
        list->setProperty("rules", QVariantList());
        QVERIFY(!call(list, "commitDraft").toBool());
        QCOMPARE(list->property("editorMessage").toString(),
                 QStringLiteral("Deleted on another device. Save to add it as a new rule."));
        QCOMPARE(list->property("draftRuleId").toString(), QString());
        QVERIFY(list->property("draftOpen").toBool());

        list->setProperty("rules", QVariantList{rule(QStringLiteral("r9"), QStringLiteral("Old text"),
                                                     {{QStringLiteral("changedElsewhere"), QStringLiteral("New text")}})});
        QMetaObject::invokeMethod(list, "beginEdit", Q_ARG(QVariant, QStringLiteral("r9")));
        settle(list);
        QCOMPARE(textOf(findVisible(list, QStringLiteral("stylesRuleChangedElsewhere"))),
                 QStringLiteral("Changed on another device: New text"));

        const QVariantList word = call(list, "rangesOf", {QStringLiteral("bomb"), QStringLiteral("do not bomb anyone")}).toList();
        QCOMPARE(word.size(), 1);
        QCOMPARE(word.at(0).toMap().value(QStringLiteral("start")).toInt(), 7);
        QCOMPARE(call(list, "rangesOf", {QStringLiteral("bomb"), QStringLiteral("do not bombard anyone")}).toList().size(), 0);
        QCOMPARE(call(list, "rangesOf", {QStringLiteral("bomb"), QStringLiteral("thebomb")}).toList().size(), 0);

        list->setProperty("errorKind", QStringLiteral("rule_unsafe"));
        list->setProperty("unsafeParts", QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("bomb")}}});
        list->setProperty("draftText", QStringLiteral("do not bomb anyone"));
        settle(list);
        QCOMPARE(list->property("marksHelp").toString(), QStringLiteral("Kivi can't use \"bomb\"."));
        auto *markedRow = findItem(list, QStringLiteral("stylesRuleRow-r9"));
        QVERIFY(markedRow);
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMark-0")));
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMarksHelp")));
        QTRY_VERIFY(call(markedRow, "underlineCount").toInt() > 0);
        QCOMPARE(list->property("editorMessage").toString(),
                 QStringLiteral("This rule was flagged as unsafe. Rules can only describe how your text should look, not ask Kivi to do something. Edit and try saving again."));
        QCOMPARE(accessibleText(findVisible(list, QStringLiteral("stylesRuleEditorField")), QAccessible::Description),
                 QStringLiteral("Kivi can't use \"bomb\"."));
        auto *markedField = findVisible(list, QStringLiteral("stylesRuleEditorField"));
        markedField->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_X);
        settle(list);
        QCOMPARE(list->property("marksHelp").toString(), QString());
        QCOMPARE(call(markedRow, "underlineCount").toInt(), 0);
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMark-0")));

        list->setProperty("errorKind", QStringLiteral("rule_not_a_rule"));
        list->setProperty("unsafeParts", QVariantList());
        list->setProperty("notRuleParts", QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("hello")}}});
        list->setProperty("draftText", QStringLiteral("say hello there"));
        settle(list);
        QCOMPARE(list->property("marksHelp").toString(), QStringLiteral("Not a rule: \"hello\"."));

        const QVariant help = call(list, "accessibilityHelp",
                                   {QStringLiteral("abcdefghij"),
                                    QVariantList{QVariantMap{{QStringLiteral("start"), 0}, {QStringLiteral("length"), 5}}},
                                    QVariantList{QVariantMap{{QStringLiteral("start"), 0}, {QStringLiteral("length"), 10}}}});
        QCOMPARE(help.toString(), QStringLiteral("Kivi can't use \"abcde\". Not a rule: \"fghij\"."));
        const QVariant empty = call(list, "accessibilityHelp",
                                    {QStringLiteral("abc"),
                                     QVariantList{QVariantMap{{QStringLiteral("start"), 0}, {QStringLiteral("length"), 0}}},
                                     QVariantList()});
        QCOMPARE(empty.toString(), QString());
        delete list;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/styles"));
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QTemporaryDir themeDir;
            Theme theme(themeDir.path());
            theme.setAppearance(mode);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);

            auto grab = [&](QQuickItem *item, const QString &name, int width, int height) {
                QQuickWindow window;
                window.resize(width, height);
                window.setColor(theme.background());
                item->setParentItem(createThemedHost(engine, window.contentItem(), width, height));
                window.show();
                QTest::qWait(90);
                const int h = qMax(height, qCeil(item->implicitHeight()));
                window.resize(width, h);
                item->setHeight(h);
                QTest::qWait(60);
                const bool saved = window.grabWindow().save(QStringLiteral("%1/styles/%2-%3.png").arg(dir, name, mode));
                item->setParentItem(nullptr);
                delete item;
                return saved;
            };

            QQuickItem *empty = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                           {{QStringLiteral("scope"), QStringLiteral("global")}}, QSize(640, 720));
            QVERIFY(empty);
            QVERIFY(grab(empty, QStringLiteral("StylesRuleList-empty"), 640, 720));

            QQuickItem *warned = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                            {{QStringLiteral("scope"), QStringLiteral("persona")},
                                             {QStringLiteral("voice"), QStringLiteral("email")},
                                             {QStringLiteral("savedAsTyped"), true},
                                             {QStringLiteral("rules"),
                                              QVariantList{rule(QStringLiteral("r1"), QStringLiteral("Number my questions"),
                                                                {{QStringLiteral("suggestionId"), QStringLiteral("card_23")}}),
                                                           rule(QStringLiteral("r2"), QStringLiteral("Tell me the answer"),
                                                                {{QStringLiteral("dropped"),
                                                                  QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("answer")},
                                                                                           {QStringLiteral("reason"), QStringLiteral("answer")}}}}})}}},
                                            QSize(640, 640));
            QVERIFY(warned);
            QVERIFY(grab(warned, QStringLiteral("StylesRuleList-warnings"), 640, 640));

            QQuickItem *savedNotice = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleFeedback.qml"),
                                                 {{QStringLiteral("savedAsTyped"), true}}, QSize(480, 40));
            QVERIFY(savedNotice);
            QVERIFY(grab(savedNotice, QStringLiteral("StylesRuleFeedback-saved"), 480, 40));

            QQuickItem *editor = createItem(engine, QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                            {{QStringLiteral("scope"), QStringLiteral("app")},
                                             {QStringLiteral("appName"), QStringLiteral("Slack")},
                                             {QStringLiteral("suggestions"), QVariantList()},
                                             {QStringLiteral("draftOpen"), true},
                                             {QStringLiteral("draftRuleId"), QStringLiteral("r1")},
                                             {QStringLiteral("draftText"), QStringLiteral("do not bomb anyone")},
                                             {QStringLiteral("errorKind"), QStringLiteral("rule_unsafe")},
                                             {QStringLiteral("unsafeParts"),
                                              QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("bomb")}}}},
                                             {QStringLiteral("rules"),
                                              QVariantList{rule(QStringLiteral("r1"), QStringLiteral("Keep it short"))}}},
                                            QSize(640, 280));
            QVERIFY(editor);
            QVERIFY(grab(editor, QStringLiteral("StylesRuleEditor-marks"), 640, 280));
        }
    }
};

QTEST_MAIN(StylesRuleFeedbackTests)
#include "styles_rule_feedback_tests.moc"
