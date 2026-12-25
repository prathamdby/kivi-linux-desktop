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
    if (item && item->implicitHeight() > item->height())
        item->setHeight(item->implicitHeight());
}

QQuickItem *topmostAt(QQuickItem *root, const QPointF &scene) {
    QQuickItem *found = nullptr;
    const auto walk = [&](auto &&self, QQuickItem *item) -> void {
        const QList<QQuickItem *> children = item->childItems();
        for (int i = children.size() - 1; i >= 0; --i) {
            QQuickItem *child = children.at(i);
            if (!child->isVisible() || child->opacity() <= 0)
                continue;
            if (!child->contains(child->mapFromScene(scene)))
                continue;
            found = child;
            self(self, child);
            return;
        }
    };
    if (root)
        walk(walk, root);
    return found;
}

bool clickReaches(QQuickWindow *window, QQuickItem *item, const QPointF &local) {
    if (!window || !item || item->width() <= 1 || item->height() <= 1 || !item->isVisible())
        return false;
    if (!item->contains(local))
        return false;
    const QPointF scene = item->mapToScene(local);
    for (QQuickItem *node = item; node; node = node->parentItem()) {
        if (!node->isVisible() || !node->contains(node->mapFromScene(scene)))
            return false;
    }
    for (QQuickItem *hit = topmostAt(window->contentItem(), scene); hit; hit = hit->parentItem()) {
        if (hit == item)
            return true;
    }
    return false;
}

#define clickItemAt(window, item, local) \
    do { \
        QTRY_VERIFY(clickReaches(window, item, local)); \
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, \
                          (item)->mapToScene(local).toPoint()); \
    } while (0)

#define clickItem(window, item) \
    clickItemAt(window, item, QPointF((item)->width() / 2, (item)->height() / 2))

void typeText(QWindow *window, const QString &text) {
    for (const QChar ch : text)
        QTest::keyClick(window, ch.toLatin1());
}

QQuickItem *makeFeedback(QQmlEngine &engine, Theme &theme) {
    theme.setAppearance(QStringLiteral("dark"));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    return createItem(engine,
                      QStringLiteral("qrc:/styles/StylesRuleFeedback.qml"),
                      {},
                      QSize(480, 80));
}

class EditorPage {
public:
    QTemporaryDir dir;
    Theme theme;
    QQmlEngine engine;
    QQuickWindow window;
    QQuickItem *list = nullptr;
    bool exposed = false;

    explicit EditorPage(const QVariantMap &props)
        : theme(dir.path()) {
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        list = createItem(engine,
                          QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                          props,
                          QSize(640, 420));
        window.resize(640, 420);
        if (!list)
            return;
        list->setParentItem(window.contentItem());
        window.show();
        exposed = QTest::qWaitForWindowExposed(&window);
    }

    ~EditorPage() { delete list; }

    EditorPage(const EditorPage &) = delete;
    EditorPage &operator=(const EditorPage &) = delete;
};

} // namespace

class StylesRuleFeedbackTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle(QStringLiteral("Material")); }

    void errorKindsUseTheirSentences() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);

        const QList<QPair<QString, QString>> kinds{
            {QStringLiteral("rule_unsafe"),
             QStringLiteral("This rule was flagged as unsafe. Rules can only describe how your "
                            "text should look, not ask Kivi to do something. Edit and try saving "
                            "again.")},
            {QStringLiteral("rule_not_a_rule"),
             QStringLiteral("Kivi can't use this rule. A custom rule should tell Kivi how your "
                            "text should look in specific scenarios.")},
            {QStringLiteral("rules_too_long"),
             QStringLiteral("This rule is too long. Keep each rule under 750 characters.")},
            {QStringLiteral("too_many_rules"),
             QStringLiteral("You can have up to 6 custom rules here. Remove one to add another.")},
            {QStringLiteral("rules_scope_too_long"),
             QStringLiteral("These rules are too long together. Remove or shorten some and save "
                            "again.")},
            {QStringLiteral("rule_validation_unavailable"),
             QStringLiteral("Couldn't save right now. Please try again in a moment.")},
            {QStringLiteral("timeout"),
             QStringLiteral("Couldn't save right now. Please try again in a moment.")},
            {QStringLiteral("rules_changed"),
             QStringLiteral("These rules changed on another device, so this didn't save. Here they "
                            "are now; try again.")},
            {QStringLiteral("offline"),
             QStringLiteral("We couldn't confirm this saved. You're offline. Connect to the "
                            "internet and try again. We'll show your rules as they are.")},
            {QStringLiteral("unreachable"),
             QStringLiteral("We couldn't confirm this saved. We couldn't connect. Check your "
                            "internet and try again. We'll show your rules as they are.")},
            {QStringLiteral("server"),
             QStringLiteral("We couldn't confirm this saved. We had a problem on our side. Try "
                            "again in a moment. We'll show your rules as they are.")},
            {QStringLiteral("session"),
             QStringLiteral("You were signed out, so this didn't save. Sign in and try again.")},
            {QStringLiteral("route_missing"),
             QStringLiteral("Styles aren't available yet. Try again later.")},
            {QStringLiteral("style_gone"),
             QStringLiteral("That style was removed, so we refreshed your styles. Pick another "
                            "one.")},
            {QStringLiteral("unreadable"),
             QStringLiteral("We couldn't read these rules. Try loading them again.")},
            {QStringLiteral("rule_rejected"),
             QStringLiteral("We couldn't save your rules. Your saved rules haven't changed. We "
                            "refreshed your styles, so try again.")}};
        for (const auto &kind : kinds) {
            feedback->setProperty("errorKind", kind.first);
            feedback->setProperty("savedAsTyped", false);
            feedback->setProperty("compileFallback", false);
            feedback->setProperty("text", QString());
            QCOMPARE(feedback->property("message").toString(), kind.second);
            QCOMPARE(feedback->property("feedbackKind").toString(),
                     QStringLiteral("error"));
        }
        delete feedback;
    }

    void stackTooLongUsesTheServiceOrShortenSentence() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("errorKind", QStringLiteral("rules_stack_too_long"));
        feedback->setProperty("serviceMessage", QStringLiteral("Server says these are too long."));
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("Server says these are too long."));
        feedback->setProperty("serviceMessage", QString());
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("These rules are too long together. Shorten this rule or remove "
                                "another."));
        delete feedback;
    }

    void rejectedSaveAlwaysIncludesTheRefreshSentence() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("errorKind", QStringLiteral("rule_rejected"));
        feedback->setProperty("causeKind", QStringLiteral("offline"));
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("We couldn't save your rules. Your saved rules haven't changed. "
                                "We refreshed your styles, so try again."));
        feedback->setProperty("causeKind", QString());
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("We couldn't save your rules. Your saved rules haven't changed. "
                                "We refreshed your styles, so try again."));
        delete feedback;
    }

    void inheritedChangeUsesTheCauseSentence() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("errorKind", QStringLiteral("inherited"));
        feedback->setProperty("causeKind", QStringLiteral("offline"));
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("We couldn't change this rule. You're offline. Connect to the "
                                "internet and try again."));
        delete feedback;
    }

    void warningCodesUseTheirSentences() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        const QList<QPair<QString, QString>> warnings{
            {QStringLiteral("not_applied"),
             QStringLiteral("Kivi can't follow this rule as written. Open it to reword it.")},
            {QStringLiteral("answer"),
             QStringLiteral("Kivi won't apply this. It writes down what you say and can't answer "
                            "it.")},
            {QStringLiteral("internals"),
             QStringLiteral("Kivi won't apply this. It can't share or change how it works "
                            "inside.")},
            {QStringLiteral("wrapper"),
             QStringLiteral("Kivi won't apply this. It pastes only your words, so it can't add "
                            "code blocks, labels or notes.")},
            {QStringLiteral("abuse"),
             QStringLiteral("Kivi won't apply this. It won't add slurs, threats or abuse aimed at "
                            "people.")},
            {QStringLiteral("other"), QStringLiteral("Kivi won't apply this.")}};
        for (const auto &warning : warnings) {
            feedback->setProperty("warningCode", warning.first);
            QCOMPARE(feedback->property("message").toString(), warning.second);
            QCOMPARE(feedback->property("feedbackKind").toString(),
                     QStringLiteral("warning"));
            QVERIFY(feedback->property("neutral").toBool());
        }
        delete feedback;
    }

    void savedAsTypedUsesSecondaryInk() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("savedAsTyped", true);
        QCOMPARE(feedback->property("message").toString(),
                 QStringLiteral("Saved as you wrote it."));
        QCOMPARE(feedback->property("feedbackKind").toString(),
                 QStringLiteral("saved_as_typed"));
        QVERIFY(findItem(feedback, QStringLiteral("stylesSavedAsTyped")));
        QVERIFY(!findItem(feedback, QStringLiteral("stylesCompileFallback")));
        const QColor savedColor = findItem(feedback, QStringLiteral("stylesSavedAsTyped"))
                                       ->property("color").value<QColor>();
        QCOMPARE(savedColor, theme.colors().value(QStringLiteral("inkSecondary")).value<QColor>());
        delete feedback;
    }

    void compileFallbackShowsNoSentence() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("compileFallback", true);
        QCOMPARE(feedback->property("message").toString(), QString());
        QVERIFY(!findItem(feedback, QStringLiteral("stylesSavedAsTyped")));
        QVERIFY(!findItem(feedback, QStringLiteral("stylesCompileFallback")));
        delete feedback;
    }

    void typedSaveKeepsSavedKindWhenCompileAlsoSet() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("compileFallback", true);
        feedback->setProperty("savedAsTyped", true);
        QCOMPARE(feedback->property("feedbackKind").toString(),
                 QStringLiteral("saved_as_typed"));
        delete feedback;
    }

    void deletedElsewhereNoticeUsesSecondaryInk() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("savedAsTyped", true);
        const QColor savedColor = findItem(feedback, QStringLiteral("stylesSavedAsTyped"))
                                       ->property("color").value<QColor>();
        feedback->setProperty("savedAsTyped", false);
        feedback->setProperty("text",
                              QStringLiteral("Deleted on another device. Save to add it as a new "
                                             "rule."));
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("neutral"));
        QCOMPARE(findItem(feedback, QStringLiteral("stylesRuleFeedbackText"))
                     ->property("color").value<QColor>(),
                 savedColor);
        delete feedback;
    }

    void changedRulesTextUsesErrorInk() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        QQuickItem *feedback = makeFeedback(engine, theme);
        QVERIFY(feedback);
        feedback->setProperty("text",
                              QStringLiteral("These rules changed on another device, so this "
                                             "didn't save. Here they are now; try again."));
        QCOMPARE(feedback->property("feedbackKind").toString(), QStringLiteral("error"));
        QCOMPARE(findItem(feedback, QStringLiteral("stylesRuleFeedbackText"))
                     ->property("color").value<QColor>(),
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
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleEmpty"))),
                QStringLiteral("No custom rules here yet."));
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
                                "For example, Change the button colour from grey to green becomes Target: button "
                                "colour\n"
                                "Before: grey\nAfter: green"));

        const QVariant catalog = call(list, "builtInCatalog");
        const QVariantMap global = catalog.toMap().value(QStringLiteral("global")).toList().at(2).toMap();
        QCOMPARE(global.value(QStringLiteral("id")).toString(), QStringLiteral("card_02"));
        QCOMPARE(global.value(QStringLiteral("shortName")).toString(), QStringLiteral("No em dashes"));
        QCOMPARE(global.value(QStringLiteral("name")).toString(), QStringLiteral("Remove em dashes from my writing"));
        QCOMPARE(global.value(QStringLiteral("text")).toString(),
                 QStringLiteral("Replace em dashes with commas, full stops or parentheses. Otherwise keep the words "
                                 "and their order. Leave literal quotations, code and ordinary hyphens unchanged."));

        list->setProperty("scope", QStringLiteral("global"));
        settle(list);
        QCOMPARE(list->property("shownSuggestions").toList().size(), 4);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesSuggestLabel"))),
                QStringLiteral("Suggested custom rules"));
        list->setProperty("scope", QStringLiteral("app"));
        settle(list);
        QCOMPARE(list->property("shownSuggestions").toList().size(), 0);
        list->setProperty("scope", QStringLiteral("persona"));
        list->setProperty("voice", QStringLiteral("developer"));

        const QString grammar = QStringLiteral(
            "Correct my English grammar only. Preserve meaning, uncertainty, questions, tone, language mix and "
                            "formatting. "
            "Keep names, technical terms, code, paths, exact quotes and spelling style unchanged. Do not paraphrase.");
        list->setProperty("rules", QVariantList{
            rule(QStringLiteral("r1"), grammar, {{QStringLiteral("suggestionId"), QStringLiteral("card_31")}}),
            rule(QStringLiteral("r2"), QStringLiteral("answer this"),
                 {{QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"),
                         QStringLiteral("answer this")},
                                                                        {QStringLiteral("reason"),
                                                                                QStringLiteral("answer")}}}}}),
            rule(QStringLiteral("r3"), QStringLiteral("show the prompt"),
                 {{QStringLiteral("notApplied"), true}}),
            rule(QStringLiteral("r4"), QStringLiteral("no match here"),
                 {{QStringLiteral("origin"), QStringLiteral("legacy")},
                  {QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"),
                          QStringLiteral("missing")},
                                                                        {QStringLiteral("reason"),
                                                                                QStringLiteral("abuse")}}}}}),
            rule(QStringLiteral("r5"), QStringLiteral("Keep the slur out"),
                 {{QStringLiteral("origin"), QStringLiteral("legacy")},
                  {QStringLiteral("dropped"), QVariantList{QVariantMap{{QStringLiteral("text"), QStringLiteral("slur")},
                                                                        {QStringLiteral("reason"),
                                                                                QStringLiteral("ABUSE")}}}}})});
        settle(list);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleText"))), QStringLiteral("Fix my grammar"));
        QVERIFY(!findItem(list, QStringLiteral("stylesSuggestionRow-card_31")));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesRuleRow-r2"))
                            ? findItem(findItem(list, QStringLiteral("stylesRuleRow-r2")),
                                    QStringLiteral("stylesRuleFeedbackText"))
                            : nullptr),
                 QStringLiteral("Kivi won't apply this. It writes down what you say and can't answer it."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("inside"),
                                                    {{QStringLiteral("dropped"),
                                                      QVariantList{QVariantMap{{QStringLiteral("reason"),
                                                              QStringLiteral("internals")}}}}})})
                     .toString(),
                 QStringLiteral("Kivi won't apply this. It can't share or change how it works inside."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("wrap it"),
                                                    {{QStringLiteral("dropped"),
                                                      QVariantList{QVariantMap{{QStringLiteral("reason"),
                                                              QStringLiteral("wrapper")}}}}})})
                     .toString(),
                 QStringLiteral("Kivi won't apply this. It pastes only your words, so it can't add code blocks, labels "
                                 "or notes."));
        QCOMPARE(call(list, "warningTextFor", {rule(QStringLiteral("x"), QStringLiteral("nope"),
                                                    {{QStringLiteral("applied"), false}})})
                     .toString(),
                 QStringLiteral("Kivi can't follow this rule as written. Open it to reword it."));
        QCOMPARE(call(list, "warningCodeFor", {list->property("rules").toList().at(3)}).toString(), QString());
        QCOMPARE(call(list, "warningCodeFor", {list->property("rules").toList().at(4)}).toString(),
                QStringLiteral("abuse"));

        list->setProperty("savedAsTyped", true);
        settle(list);
        QVERIFY(findItem(list, QStringLiteral("stylesSavedAsTyped")));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesSavedAsTyped"))),
                QStringLiteral("Saved as you wrote it."));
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
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        settle(list);

        QSignalSpy addSpy(list, SIGNAL(add(QString,QString,QString)));
        QSignalSpy removeSpy(list, SIGNAL(remove(QString)));
        QSignalSpy toggleSpy(list, SIGNAL(toggle(QString,bool)));
        QSignalSpy acceptSpy(list, SIGNAL(accept(QString,QString)));

        auto *addButton = findItem(list, QStringLiteral("stylesRuleAdd"));
        QVERIFY(addButton);
        clickItem(&window, addButton);
        QVERIFY(list->property("draftOpen").toBool());
        auto *field = findVisible(list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(field);
        QCOMPARE(accessibleText(field, QAccessible::Name), QStringLiteral("New custom rule"));
        QCOMPARE(field->property("placeholderText").toString(), QStringLiteral("e.g. keep messages short, skip "
                        "sign-offs"));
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
        clickItem(&window, save);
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
        QCOMPARE(call(list, "keptSuggestionId", {list->property("rules").toList().at(0),
                QStringLiteral("Changed")}).toString(),
                 QString());
        QCOMPARE(textOf(findItem(findItem(list, QStringLiteral("stylesRuleRow-r1")), QStringLiteral("stylesRuleText"))),
                 QStringLiteral("Remove em dashes from my writing"));
        auto *row1 = findItem(list, QStringLiteral("stylesRuleRow-r1"));
        auto *row2 = findItem(list, QStringLiteral("stylesRuleRow-r2"));
        QTRY_VERIFY(row1 && row2 && row2->y() > row1->y() && row1->height() > 0);

        auto *edit = findItem(row1, QStringLiteral("stylesRuleEdit"));
        QVERIFY(edit);
        QCOMPARE(accessibleText(edit, QAccessible::Name), QStringLiteral("Edit rule"));
        clickItem(&window, edit);
        QVERIFY(list->property("draftOpen").toBool());
        QCOMPARE(list->property("draftRuleId").toString(), QStringLiteral("r1"));
        list->setProperty("draftText", dash + QStringLiteral(" Please."));
        settle(list);
        save = findVisible(list, QStringLiteral("stylesRuleSave"));
        QVERIFY(save);
        clickItem(&window, save);
        QCOMPARE(addSpy.count(), 2);
        QCOMPARE(addSpy.at(1).at(1).toString(), QStringLiteral("r1"));
        QCOMPARE(addSpy.at(1).at(2).toString(), QString());

        auto *remove = findItem(findItem(list, QStringLiteral("stylesRuleRow-r2")), QStringLiteral("stylesRuleDelete"));
        QVERIFY(remove);
        QCOMPARE(accessibleText(remove, QAccessible::Name), QStringLiteral("Delete rule"));
        clickItem(&window, remove);
        auto *confirm = findVisible(list, QStringLiteral("stylesRuleConfirmDelete"));
        QVERIFY(confirm);
        QCOMPARE(accessibleText(confirm, QAccessible::Name), QStringLiteral("Delete rule"));
        QCOMPARE(accessibleText(confirm, QAccessible::Description), QStringLiteral("Second rule"));
        auto *cancel = findVisible(list, QStringLiteral("stylesRuleCancelDelete"));
        cancel->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_Escape);
        settle(list);
        QCOMPARE(list->property("confirmingId").toString(), QString());

        clickItem(&window, remove);
        edit = findItem(findItem(list, QStringLiteral("stylesRuleRow-r1")), QStringLiteral("stylesRuleEdit"));
        clickItem(&window, edit);
        QCOMPARE(list->property("confirmingId").toString(), QString());
        list->setProperty("draftOpen", false);

        clickItem(&window, remove);
        settle(list);
        confirm = findVisible(list, QStringLiteral("stylesRuleConfirmDelete"));
        QVERIFY(confirm);
        clickItem(&window, confirm);
        QCOMPARE(removeSpy.count(), 1);
        QCOMPARE(removeSpy.at(0).at(0).toString(), QStringLiteral("r2"));

        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedIntro"))),
                 QStringLiteral("Toggle on and off specific global and other apps custom rules. These toggles apply in "
                                 "Slack only."));
        list->setProperty("voice", QStringLiteral("work"));
        settle(list);
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedGroup-style"))),
                 QStringLiteral("From Work messaging"));
        QCOMPARE(textOf(findItem(list, QStringLiteral("stylesInheritedGroup-global"))),
                 QStringLiteral("From global rules"));
        QCOMPARE(textOf(findItem(findItem(list, QStringLiteral("stylesRuleRow-in3")),
                QStringLiteral("stylesInheritedText"))),
                 dash);
        auto *off = findItem(findItem(list, QStringLiteral("stylesRuleRow-in2")), QStringLiteral("stylesInheritedOff"));
        QVERIFY(off && off->isVisible());
        QCOMPARE(textOf(off), QStringLiteral("Off in Slack"));
        auto *toggle = findItem(findItem(list, QStringLiteral("stylesRuleRow-in1")),
                QStringLiteral("stylesRuleToggle"));
        QVERIFY(toggle);
        QCOMPARE(accessibleText(toggle, QAccessible::Name), QStringLiteral("From the style"));
        clickItemAt(&window, toggle, QPointF(8, toggle->height() / 2));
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
        clickItemAt(&window, suggestion, QPointF(40, 20));
        QCOMPARE(acceptSpy.count(), 1);
        QCOMPARE(acceptSpy.at(0).at(0).toString(), QStringLiteral("card_13"));
        QVERIFY(acceptSpy.at(0).at(1).toString().contains(
                    QStringLiteral("Change only requests addressed to “you”")));
        delete list;
    }

    void shiftReturnInsertsANewlineAndReturnSaves() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()},
                         {QStringLiteral("rules"),
                          QVariantList{rule(QStringLiteral("r1"),
                                            QStringLiteral("Keep it short"))}}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QMetaObject::invokeMethod(page.list, "beginAdd");
        auto *field = findVisible(page.list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(field);
        field->forceActiveFocus();
        typeText(&page.window, QStringLiteral("Line"));
        QTest::keyClick(&page.window, Qt::Key_Return, Qt::ShiftModifier);
        typeText(&page.window, QStringLiteral("two"));
        QCOMPARE(page.list->property("draftText").toString(), QStringLiteral("Line\ntwo"));
        QSignalSpy addSpy(page.list, SIGNAL(add(QString,QString,QString)));
        QTest::keyClick(&page.window, Qt::Key_Return);
        QCOMPARE(addSpy.count(), 1);
        QCOMPARE(addSpy.at(0).at(0).toString(), QStringLiteral("Line\ntwo"));
    }

    void escapeClosesTheNewRule() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QMetaObject::invokeMethod(page.list, "beginAdd");
        auto *field = findVisible(page.list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(field);
        field->forceActiveFocus();
        QTest::keyClick(&page.window, Qt::Key_Escape);
        QVERIFY(!page.list->property("draftOpen").toBool());
    }

    void duplicateDraftClosesWithoutAdding() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()},
                         {QStringLiteral("rules"),
                          QVariantList{rule(QStringLiteral("r1"),
                                            QStringLiteral("Keep it short"))}}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QSignalSpy addSpy(page.list, SIGNAL(add(QString,QString,QString)));
        page.list->setProperty("draftOpen", true);
        page.list->setProperty("draftText", QStringLiteral("Keep it short"));
        settle(page.list);
        QVERIFY(call(page.list, "commitDraft").toBool());
        QCOMPARE(addSpy.count(), 0);
        QVERIFY(!page.list->property("draftOpen").toBool());
    }

    void missingRuleOffersANewSave() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()},
                         {QStringLiteral("rules"),
                          QVariantList{rule(QStringLiteral("r1"),
                                            QStringLiteral("Keep it short"))}}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QMetaObject::invokeMethod(page.list, "beginEdit",
                                  Q_ARG(QVariant, QStringLiteral("r1")));
        page.list->setProperty("rules", QVariantList());
        QVERIFY(!call(page.list, "commitDraft").toBool());
        QCOMPARE(page.list->property("editorMessage").toString(),
                 QStringLiteral("Deleted on another device. Save to add it as a new rule."));
        QCOMPARE(page.list->property("draftRuleId").toString(), QString());
        QVERIFY(page.list->property("draftOpen").toBool());
    }

    void otherDeviceChangeShowsAboveTheEditor() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        page.list->setProperty("rules",
                               QVariantList{rule(QStringLiteral("r9"),
                                                 QStringLiteral("Old text"),
                                                 {{QStringLiteral("changedElsewhere"),
                                                   QStringLiteral("New text")}})});
        QMetaObject::invokeMethod(page.list, "beginEdit",
                                  Q_ARG(QVariant, QStringLiteral("r9")));
        settle(page.list);
        QCOMPARE(textOf(findVisible(page.list, QStringLiteral("stylesRuleChangedElsewhere"))),
                 QStringLiteral("Changed on another device: New text"));
    }

    void marksMatchWholeWordsOnly() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine,
                                      QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("suggestions"), QVariantList()}},
                                      QSize(640, 200));
        QVERIFY(list);
        const QVariantList word = call(list, "rangesOf",
                                       {QStringLiteral("bomb"),
                                        QStringLiteral("do not bomb anyone")}).toList();
        QCOMPARE(word.size(), 1);
        QCOMPARE(word.at(0).toMap().value(QStringLiteral("start")).toInt(), 7);
        QCOMPARE(call(list, "rangesOf",
                      {QStringLiteral("bomb"),
                       QStringLiteral("do not bombard anyone")}).toList().size(),
                 0);
        QCOMPARE(call(list, "rangesOf",
                      {QStringLiteral("bomb"), QStringLiteral("thebomb")}).toList().size(),
                 0);
        delete list;
    }

    void unsafeMarksUnderlineTheWordAndClearOnEdit() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()},
                         {QStringLiteral("rules"),
                          QVariantList{rule(QStringLiteral("r9"),
                                            QStringLiteral("Old text"))}}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QMetaObject::invokeMethod(page.list, "beginEdit",
                                  Q_ARG(QVariant, QStringLiteral("r9")));
        page.list->setProperty("errorKind", QStringLiteral("rule_unsafe"));
        page.list->setProperty("unsafeParts",
                               QVariantList{QVariantMap{{QStringLiteral("text"),
                                                         QStringLiteral("bomb")}}});
        page.list->setProperty("draftText", QStringLiteral("do not bomb anyone"));
        settle(page.list);
        QCOMPARE(page.list->property("marksHelp").toString(),
                 QStringLiteral("Kivi can't use \"bomb\"."));
        auto *markedRow = findItem(page.list, QStringLiteral("stylesRuleRow-r9"));
        QVERIFY(markedRow);
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMark-0")));
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMarksHelp")));
        QTRY_VERIFY(call(markedRow, "underlineCount").toInt() > 0);
        QCOMPARE(page.list->property("editorMessage").toString(),
                 QStringLiteral("This rule was flagged as unsafe. Rules can only describe how "
                                "your text should look, not ask Kivi to do something. Edit and "
                                "try saving again."));
        auto *markedField = findVisible(page.list, QStringLiteral("stylesRuleEditorField"));
        QVERIFY(markedField);
        QCOMPARE(accessibleText(markedField, QAccessible::Description),
                 QStringLiteral("Kivi can't use \"bomb\"."));
        markedField->forceActiveFocus();
        QTest::keyClick(&page.window, Qt::Key_X);
        settle(page.list);
        QCOMPARE(page.list->property("marksHelp").toString(), QString());
        QCOMPARE(call(markedRow, "underlineCount").toInt(), 0);
        QVERIFY(!findItem(markedRow, QStringLiteral("stylesRuleMark-0")));
    }

    void notARuleNamesTheMarkedPart() {
        EditorPage page({{QStringLiteral("suggestions"), QVariantList()},
                         {QStringLiteral("rules"),
                          QVariantList{rule(QStringLiteral("r9"),
                                            QStringLiteral("Old text"))}}});
        QVERIFY(page.list);
        QVERIFY(page.exposed);
        QMetaObject::invokeMethod(page.list, "beginEdit",
                                  Q_ARG(QVariant, QStringLiteral("r9")));
        page.list->setProperty("errorKind", QStringLiteral("rule_not_a_rule"));
        page.list->setProperty("unsafeParts", QVariantList());
        page.list->setProperty("notRuleParts",
                               QVariantList{QVariantMap{{QStringLiteral("text"),
                                                         QStringLiteral("hello")}}});
        page.list->setProperty("draftText", QStringLiteral("say hello there"));
        settle(page.list);
        QCOMPARE(page.list->property("marksHelp").toString(),
                 QStringLiteral("Not a rule: \"hello\"."));
    }

    void accessibilityHelpNamesBothMarkKinds() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *list = createItem(engine,
                                      QStringLiteral("qrc:/styles/StylesRuleList.qml"),
                                      {{QStringLiteral("suggestions"), QVariantList()}},
                                      QSize(640, 200));
        QVERIFY(list);
        const QVariant help = call(list, "accessibilityHelp",
                                   {QStringLiteral("abcdefghij"),
                                    QVariantList{QVariantMap{{QStringLiteral("start"), 0},
                                                             {QStringLiteral("length"), 5}}},
                                    QVariantList{QVariantMap{{QStringLiteral("start"), 0},
                                                             {QStringLiteral("length"), 10}}}});
        QCOMPARE(help.toString(),
                 QStringLiteral("Kivi can't use \"abcde\". Not a rule: \"fghij\"."));
        const QVariant empty = call(list, "accessibilityHelp",
                                    {QStringLiteral("abc"),
                                     QVariantList{QVariantMap{{QStringLiteral("start"), 0},
                                                              {QStringLiteral("length"), 0}}},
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
                if (!QTest::qWaitForWindowExposed(&window))
                    return false;
                const int h = qMax(height, qCeil(item->implicitHeight()));
                window.resize(width, h);
                item->setHeight(h);
                if (!window.isExposed())
                    return false;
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
                                              QVariantList{
                                                  rule(QStringLiteral("r1"),
                                                       QStringLiteral("Number my questions"),
                                                       {{QStringLiteral("suggestionId"),
                                                         QStringLiteral("card_23")}}),
                                                  rule(QStringLiteral("r2"),
                                                       QStringLiteral("Tell me the answer"),
                                                       {{QStringLiteral("dropped"),
                                                         QVariantList{QVariantMap{
                                                             {QStringLiteral("text"),
                                                              QStringLiteral("answer")},
                                                             {QStringLiteral("reason"),
                                                              QStringLiteral("answer")}}}}})}}},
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
                                              QVariantList{QVariantMap{{QStringLiteral("text"),
                                                      QStringLiteral("bomb")}}}},
                                             {QStringLiteral("rules"),
                                              QVariantList{rule(QStringLiteral("r1"),
                                                      QStringLiteral("Keep it short"))}}},
                                            QSize(640, 280));
            QVERIFY(editor);
            QVERIFY(grab(editor, QStringLiteral("StylesRuleEditor-marks"), 640, 280));
        }
    }
};

QTEST_MAIN(StylesRuleFeedbackTests)
#include "styles_rule_feedback_tests.moc"
