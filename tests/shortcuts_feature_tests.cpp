// Spoken shortcuts page parts: search, paging, validation notes, undo delete.

#include "account/shortcuts_feature.h"
#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

#include <initializer_list>

using namespace Kivi;

namespace {

QStringList strings(std::initializer_list<QString> values) {
    return QStringList(values);
}

QQuickItem *createItem(QQmlEngine &engine, const QString &url, const QVariantMap &props, const QSize &size) {
    QQmlComponent component(&engine, QUrl(url));
    if (component.isError()) {
        qWarning() << component.errors();
        return nullptr;
    }
    QObject *object = component.beginCreate(engine.rootContext());
    if (!object)
        return nullptr;
    component.completeCreate();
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

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

ShortcutItem makeShortcut(const QString &id, const QString &trigger, const QString &replacement,
                          bool active = true) {
    ShortcutItem item;
    item.id = id;
    item.trigger = trigger;
    item.replacement = replacement;
    item.active = active;
    return item;
}

ShortcutPage makePage(const QVector<ShortcutItem> &items, const QString &cursor = QString(),
                      bool hasMore = false, int activeCount = -1, int activeLimit = 500) {
    ShortcutPage page;
    page.shortcuts = items;
    page.nextCursor = cursor;
    page.hasMore = hasMore;
    if (activeCount < 0) {
        activeCount = 0;
        for (const ShortcutItem &item : items)
            if (item.active)
                ++activeCount;
    }
    page.activeCount = activeCount;
    page.activeLimit = activeLimit;
    return page;
}

} // namespace

class ShortcutsFeatureTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
    }

    void parsingAndPaging() {
        const QJsonObject json{
            {QStringLiteral("shortcuts"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("s1")},
                            {QStringLiteral("trigger"), QStringLiteral("my sign-off")},
                            {QStringLiteral("replacement"), QStringLiteral("Warm regards,\nMeera")},
                            {QStringLiteral("description"), QStringLiteral("ignored in UI")},
                            {QStringLiteral("is_active"), true}},
                QJsonObject{{QStringLiteral("id"), QStringLiteral("s2")},
                            {QStringLiteral("trigger"), QStringLiteral("addr")},
                            {QStringLiteral("replacement"), QStringLiteral("12 Main St")},
                            {QStringLiteral("is_active"), false}}}},
            {QStringLiteral("next_cursor"), QStringLiteral("cursor-2")},
            {QStringLiteral("has_more"), true},
            {QStringLiteral("active_count"), 4},
            {QStringLiteral("active_limit"), 500}};
        const ShortcutPage page = shortcutPageFromJson(json);
        QCOMPARE(page.shortcuts.size(), 2);
        QCOMPARE(page.shortcuts.at(0).id, QStringLiteral("s1"));
        QCOMPARE(page.shortcuts.at(0).trigger, QStringLiteral("my sign-off"));
        QVERIFY(page.shortcuts.at(0).active);
        QVERIFY(!page.shortcuts.at(1).active);
        QCOMPARE(page.nextCursor, QStringLiteral("cursor-2"));
        QVERIFY(page.hasMore);
        QCOMPARE(page.activeCount, 4);
        QCOMPARE(page.activeLimit, 500);

        const ShortcutPage missingCounts = shortcutPageFromJson(QJsonObject{
            {QStringLiteral("shortcuts"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("a")}, {QStringLiteral("trigger"), QStringLiteral("one")},
                            {QStringLiteral("replacement"), QStringLiteral("x")}, {QStringLiteral("is_active"), true}},
                QJsonObject{{QStringLiteral("id"), QStringLiteral("b")}, {QStringLiteral("trigger"), QStringLiteral("two")},
                            {QStringLiteral("replacement"), QStringLiteral("y")}, {QStringLiteral("is_active"), false}}}}});
        QCOMPARE(missingCounts.activeCount, 1);
        QCOMPARE(missingCounts.activeLimit, 500);
        QCOMPARE(kShortcutPageSize, 50);
        QCOMPARE(kShortcutLoadAllPages, 20);

        ShortcutsModel model;
        model.installFirstPage(makePage({makeShortcut(QStringLiteral("s1"), QStringLiteral("one"), QStringLiteral("1")),
                                         makeShortcut(QStringLiteral("s2"), QStringLiteral("two"), QStringLiteral("2"))},
                                        QStringLiteral("c2"), true));
        QVERIFY(model.canLoadMore());
        QCOMPARE(model.visibleItems().size(), 2);
        QVERIFY(model.appendPage(makePage({makeShortcut(QStringLiteral("s2"), QStringLiteral("two"), QStringLiteral("2")),
                                           makeShortcut(QStringLiteral("s3"), QStringLiteral("three"), QStringLiteral("3"))},
                                          QStringLiteral("c3"), true)));
        QCOMPARE(model.allItems().size(), 3);
        QVERIFY(model.canLoadMore());
        QVERIFY(model.appendPage(makePage({}, QString(), false)));
        QVERIFY(!model.canLoadMore());

        model.installFirstPage(makePage({makeShortcut(QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("A")),
                                         makeShortcut(QStringLiteral("b"), QStringLiteral("b"), QStringLiteral("B")),
                                         makeShortcut(QStringLiteral("c"), QStringLiteral("c"), QStringLiteral("C"))},
                                        QStringLiteral("c2"), true));
        model.appendPage(makePage({makeShortcut(QStringLiteral("d"), QStringLiteral("d"), QStringLiteral("D"))},
                                  QStringLiteral("c3"), true));
        model.mergeFirstPage(makePage({makeShortcut(QStringLiteral("a2"), QStringLiteral("a2"), QStringLiteral("A2")),
                                       makeShortcut(QStringLiteral("b"), QStringLiteral("b"), QStringLiteral("B"))},
                                      QStringLiteral("c2b"), true));
        QStringList ids;
        for (const ShortcutItem &item : model.allItems())
            ids.append(item.id);
        QCOMPARE(ids, strings({QStringLiteral("a2"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")}));
        model.mergeFirstPage(makePage({makeShortcut(QStringLiteral("z"), QStringLiteral("z"), QStringLiteral("Z"))}, QString(), false));
        QCOMPARE(model.allItems().size(), 1);
        QCOMPARE(model.allItems().at(0).id, QStringLiteral("z"));
    }

    void searchNormalizationAndPreviews() {
        QCOMPARE(normalizeShortcutText(QStringLiteral("My Sign-off")), QStringLiteral("my sign off"));
        QCOMPARE(normalizeShortcutText(QStringLiteral("  My   Sign—off!! ")), QStringLiteral("my sign off"));
        QCOMPARE(normalizeShortcutText(QStringLiteral("“Hi” ‘there’")), QStringLiteral("\"hi\" 'there'"));
        QCOMPARE(normalizeShortcutText(QStringLiteral("my 🎉 sign")), QStringLiteral("my sign"));
        QCOMPARE(normalizeShortcutText(QStringLiteral("Café")), QStringLiteral("caf\u00e9"));
        QCOMPARE(normalizeShortcutText(QStringLiteral("cafe\u0301")), QStringLiteral("cafe\u0301"));
        QVERIFY(normalizeShortcutText(QStringLiteral("Café")) != normalizeShortcutText(QStringLiteral("cafe\u0301")));
        QVERIFY(shortcutContains(QStringLiteral("Café"), QStringLiteral("cafe")));
        QVERIFY(!shortcutContains(QString(QChar(0xFB01)) + QStringLiteral("le"), QStringLiteral("file")));
        QVERIFY(!shortcutContains(QStringLiteral("x\u00b2"), QStringLiteral("2")));

        const ShortcutItem signOff = makeShortcut(QStringLiteral("s1"), QStringLiteral("My Sign-off"),
                                                  QStringLiteral("Warm regards,\nPranav"));
        QVERIFY(shortcutMatches(signOff, QStringLiteral("sign off")));
        QVERIFY(shortcutMatches(signOff, QStringLiteral("MY SIGN-OFF")));
        QVERIFY(shortcutMatches(signOff, QStringLiteral("warm regards")));
        QVERIFY(shortcutMatches(signOff, QStringLiteral("Pranav")));
        QVERIFY(!shortcutMatches(signOff, QStringLiteral("unrelated")));
        QVERIFY(shortcutMatches(signOff, QStringLiteral("  ")));
        QCOMPARE(shortcutMatchCountLabel(0), QStringLiteral("0 shortcuts"));
        QCOMPARE(shortcutMatchCountLabel(1), QStringLiteral("1 shortcut"));
        QCOMPARE(shortcutMatchCountLabel(3), QStringLiteral("3 shortcuts"));

        const QVector<ShortcutRange> ranges = shortcutMatchRanges(QStringLiteral("Warm warm regards"), QStringLiteral("warm"));
        QCOMPARE(ranges.size(), 2);
        QCOMPARE(ranges.at(0).start, 0);
        QCOMPARE(ranges.at(0).length, 4);
        QCOMPARE(ranges.at(1).start, 5);
        const QVector<ShortcutHighlightSegment> segments =
            shortcutHighlightSegments(QStringLiteral("Warm regards"), QStringLiteral("warm"));
        QCOMPARE(segments.size(), 2);
        QVERIFY(segments.at(0).match);
        QCOMPARE(segments.at(0).text, QStringLiteral("Warm"));
        QVERIFY(!segments.at(1).match);
        QCOMPARE(segments.at(1).text, QStringLiteral(" regards"));

        QCOMPARE(shortcutPreview(QStringLiteral("  line one \n\n line two\t")), QStringLiteral("line one\nline two"));
        QCOMPARE(shortcutPreview(QStringLiteral("\u00A0hello")), QStringLiteral("\u00A0hello"));
        QCOMPARE(shortcutShort(QStringLiteral("my   sign-off\nplease")), QStringLiteral("my sign-off please"));
        const QString longTrigger(60, QLatin1Char('a'));
        QVERIFY(shortcutShort(longTrigger).endsWith(QStringLiteral("…")));
        QCOMPARE(shortcutShort(longTrigger).size(), 40);

        QString longText = QStringLiteral("hello ");
        longText += QString(90, QLatin1Char('a'));
        longText += QStringLiteral(" target word after");
        const QString excerpt = shortcutRowPreview(longText, QStringLiteral("target"));
        QVERIFY(excerpt.startsWith(QStringLiteral("…")));
        QVERIFY(excerpt.contains(QStringLiteral("target")));
        QVERIFY(!excerpt.contains(QStringLiteral("hello")));

        QString manyLines;
        for (int i = 0; i < 4; ++i)
            manyLines += QStringLiteral("line %1\n").arg(i);
        manyLines += QStringLiteral("the target");
        const QString lineExcerpt = shortcutRowPreview(manyLines, QStringLiteral("target"));
        QVERIFY(lineExcerpt.startsWith(QStringLiteral("…")));
        QVERIFY(lineExcerpt.contains(QStringLiteral("target")));
        QVERIFY(!lineExcerpt.contains(QStringLiteral("line 0")));
        const QString huge = QString(500, QLatin1Char('x')) + QStringLiteral(" target");
        QVERIFY(shortcutRowPreview(huge, QString()).size() <= kShortcutRowCharacters);

        QString ligatureText = QString(QChar(0xFB01)) + QString(QChar(0xFB01));
        ligatureText += QString(100, QLatin1Char('x'));
        ligatureText += QStringLiteral(" target");
        const QString ligatureExcerpt = shortcutExcerpt(ligatureText, QStringLiteral("target"));
        QVERIFY(ligatureExcerpt.contains(QStringLiteral("target")));
        QVERIFY(!ligatureExcerpt.contains(QChar(0xFB01)));
    }

    void limitsCounterAndNotes() {
        QCOMPARE(shortcutScalarCount(QStringLiteral("a😀e\u0301")), 4);
        QCOMPARE(shortcutClamp(QString(120, QLatin1Char('a')) + QStringLiteral("b"), 120), QString(120, QLatin1Char('a')));
        const QString family = QStringLiteral("👨‍👩‍👧‍👦");
        QCOMPARE(shortcutScalarCount(family), 7);
        const QString atBoundary = QString(119, QLatin1Char('a')) + family;
        QCOMPARE(shortcutClamp(atBoundary, 120), QString(119, QLatin1Char('a')));
        QCOMPARE(shortcutClamp(QString(118, QLatin1Char('a')) + family + QStringLiteral("z"), 125),
                 QString(118, QLatin1Char('a')) + family);
        QCOMPARE(shortcutClamp(QStringLiteral("e\u0301x"), 2), QStringLiteral("e\u0301"));
        QCOMPARE(shortcutClamp(QStringLiteral("e\u0301x"), 1), QString());
        QCOMPARE(shortcutClamp(QString(16001, QLatin1Char('a')), 16000).size(), 16000);

        QCOMPARE(shortcutTextCountLabel(14999), QString());
        QCOMPARE(shortcutTextCountLabel(15000), QStringLiteral("15,000 of 16,000 characters"));
        QCOMPARE(shortcutTextCountLabel(15999), QStringLiteral("15,999 of 16,000 characters"));
        QCOMPARE(shortcutTextCountLabel(16000), QStringLiteral("16,000 characters is the most a shortcut can hold."));

        const QVector<ShortcutItem> existing{
            makeShortcut(QStringLiteral("s1"), QStringLiteral("my sign-off"), QStringLiteral("Warm regards")),
        };
        ShortcutTriggerNote note = shortcutTriggerNote(QString(), QString(), existing);
        QCOMPARE(note.kind, QStringLiteral("none"));
        QVERIFY(note.message.isEmpty());
        note = shortcutTriggerNote(QString(), QStringLiteral("!!!"), existing);
        QCOMPARE(note.kind, QStringLiteral("noletters"));
        QCOMPARE(note.message, QStringLiteral("Use at least one letter or number."));
        note = shortcutTriggerNote(QString(), QStringLiteral("My Sign off!"), existing);
        QCOMPARE(note.kind, QStringLiteral("duplicate"));
        QCOMPARE(note.duplicateId, QStringLiteral("s1"));
        QCOMPARE(note.message, QStringLiteral("You already have “my sign-off”."));
        note = shortcutTriggerNote(QStringLiteral("s1"), QStringLiteral("My Sign-off"), existing);
        QCOMPARE(note.kind, QStringLiteral("none"));
        note = shortcutTriggerNote(QString(), QStringLiteral("thanks"), existing);
        QCOMPARE(note.kind, QStringLiteral("oneword"));
        QVERIFY(note.message.contains(QStringLiteral("Two or three words are safer.")));
        QVERIFY(note.message.startsWith(QStringLiteral("Kivi will type this every time you say “thanks”")));
        note = shortcutTriggerNote(QString(), QStringLiteral("thank you"), existing);
        QCOMPARE(note.kind, QStringLiteral("none"));

        QVERIFY(!shortcutCanSave(QString(), QStringLiteral("text"), true, false, true, ShortcutTriggerNote{}));
        QVERIFY(!shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("  "), true, false, true, ShortcutTriggerNote{}));
        QVERIFY(shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), true, false, true, ShortcutTriggerNote{}));
        QVERIFY(!shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), true, false, false, ShortcutTriggerNote{}));
        ShortcutTriggerNote noLetters;
        noLetters.kind = QStringLiteral("noletters");
        QVERIFY(!shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), true, false, true, noLetters));
        ShortcutTriggerNote duplicate;
        duplicate.kind = QStringLiteral("duplicate");
        QVERIFY(!shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), true, false, true, duplicate));
        ShortcutTriggerNote oneWord;
        oneWord.kind = QStringLiteral("oneword");
        QVERIFY(shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), true, false, true, oneWord));
        QCOMPARE(shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), false, false, true, ShortcutTriggerNote{}), false);
        QCOMPARE(shortcutCanSave(QStringLiteral("phrase"), QStringLiteral("text"), false, true, true, ShortcutTriggerNote{}), true);
    }

    void requestsAndErrors() {
        const QJsonObject create = shortcutCreateRequest(QStringLiteral("  my sign-off  "),
                                                         QStringLiteral("Warm regards"),
                                                         QStringLiteral("11111111-2222-3333-4444-555555555555"));
        QCOMPARE(create.keys().size(), 4);
        QCOMPARE(create.value(QStringLiteral("creation_id")).toString(), QStringLiteral("11111111-2222-3333-4444-555555555555"));
        QCOMPARE(create.value(QStringLiteral("trigger")).toString(), QStringLiteral("my sign-off"));
        QCOMPARE(create.value(QStringLiteral("replacement")).toString(), QStringLiteral("Warm regards"));
        QCOMPARE(create.value(QStringLiteral("description")).toString(), QString());

        const QJsonObject createWithDescription = shortcutCreateRequest(QStringLiteral("phrase"),
                                                                         QStringLiteral("text"),
                                                                         QStringLiteral("id"),
                                                                         QStringLiteral("note"));
        QCOMPARE(createWithDescription.value(QStringLiteral("description")).toString(), QStringLiteral("note"));

        ShortcutItem base = makeShortcut(QStringLiteral("s1"), QStringLiteral("my sign-off"),
                                         QStringLiteral("Warm regards"));
        base.description = QStringLiteral("old note");
        QVERIFY(shortcutEditRequest(base, QStringLiteral("my sign-off"), QStringLiteral("Warm regards"),
                                    QStringLiteral("old note")).isEmpty());
        const QJsonObject cleared = shortcutEditRequest(base, QStringLiteral("my sign-off"),
                                                        QStringLiteral("Warm regards"), QString());
        QCOMPARE(cleared.keys().size(), 1);
        QCOMPARE(cleared.value(QStringLiteral("description")).toString(), QString());
        const QJsonObject editTrigger = shortcutEditRequest(base, QStringLiteral("  my sign-off "),
                                                            QStringLiteral("Warm regards"),
                                                            QStringLiteral("old note"));
        QVERIFY(editTrigger.isEmpty());
        const QJsonObject editOne = shortcutEditRequest(base, QStringLiteral("cheers"), QStringLiteral("Warm regards"),
                                                        QStringLiteral("old note"));
        QCOMPARE(editOne.keys().size(), 1);
        QCOMPARE(editOne.value(QStringLiteral("trigger")).toString(), QStringLiteral("cheers"));
        const QJsonObject editTwo = shortcutEditRequest(base, QStringLiteral("cheers"), QStringLiteral("Kind regards"),
                                                        QStringLiteral("old note"));
        QCOMPARE(editTwo.keys().size(), 2);
        const QJsonObject editDesc = shortcutEditRequest(base, QStringLiteral("my sign-off"), QStringLiteral("Warm regards"), QStringLiteral("new note"));
        QCOMPARE(editDesc.keys().size(), 1);
        QCOMPARE(editDesc.value(QStringLiteral("description")).toString(), QStringLiteral("new note"));

        QCOMPARE(shortcutAtLimitCopy(500),
                 QStringLiteral("You have 500 shortcuts, the most Kivi keeps. Delete one to add another."));
        QCOMPARE(shortcutAtLimitCopy(1000),
                 QStringLiteral("You have 1,000 shortcuts, the most Kivi keeps. Delete one to add another."));
        QCOMPARE(shortcutDeletedCopy(QStringLiteral("my sign-off")), QStringLiteral("Deleted “my sign-off”"));
        QCOMPARE(shortcutDeletedCopy(QString(60, QLatin1Char('x'))),
                 QStringLiteral("Deleted “") + shortcutShort(QString(60, QLatin1Char('x'))) + QStringLiteral("”"));
        QCOMPARE(shortcutDeleteFailedCopy(QStringLiteral("my sign-off")),
                 QStringLiteral("We couldn’t delete “my sign-off”. Try again."));
        QCOMPARE(shortcutGoneCopy(),
                 QStringLiteral("This shortcut was deleted. Copy your text, then add it again."));

        QCOMPARE(shortcutSaveErrorMessage(409, QStringLiteral("{\"error\":\"duplicate\"}"), true, 500),
                 QStringLiteral("You already have a shortcut with this phrase. Try another one."));
        QCOMPARE(shortcutSaveErrorMessage(409, QStringLiteral("{\"error\":\"limit\"}"), true, 500),
                 QStringLiteral("You have 500 shortcuts, the most Kivi keeps. Delete one to add this."));
        QCOMPARE(shortcutSaveErrorMessage(500, QStringLiteral("boom"), true, 500),
                 QStringLiteral("We couldn’t add this shortcut. It’s still here, so try again."));
        QCOMPARE(shortcutSaveErrorMessage(500, QStringLiteral("boom"), false, 500),
                 QStringLiteral("We couldn’t save your changes. They’re still here, so try again."));
        QCOMPARE(shortcutSaveErrorMessage(404, QString(), false, 500, true), shortcutGoneCopy());
        QCOMPARE(shortcutSaveOutcome(409, QStringLiteral("limit"), false), ShortcutSaveOutcome::Limit);
        QCOMPARE(shortcutSaveOutcome(409, QStringLiteral("dup"), false), ShortcutSaveOutcome::Duplicate);
        QCOMPARE(shortcutSaveOutcome(404, QString(), true), ShortcutSaveOutcome::Gone);
        QCOMPARE(shortcutSaveOutcome(404, QString(), false), ShortcutSaveOutcome::Failed);
        QCOMPARE(shortcutSaveErrorMessage(404, QString(), false, 500, false),
                 QStringLiteral("We couldn’t save your changes. They’re still here, so try again."));
        QCOMPARE(shortcutSaveOutcome(500, QStringLiteral("limit reached"), false), ShortcutSaveOutcome::Failed);
        QCOMPARE(shortcutSaveOutcome(0, QStringLiteral("You've reached the shortcut limit."), false),
                 ShortcutSaveOutcome::Limit);
        QCOMPARE(shortcutSaveOutcome(0, QStringLiteral("That spoken phrase is already in use."), false),
                 ShortcutSaveOutcome::Duplicate);
        QCOMPARE(shortcutSaveOutcome(500, QString(), false), ShortcutSaveOutcome::Failed);
        QCOMPARE(shortcutLoadMoreFailedCopy(), QStringLiteral("We couldn’t load more shortcuts."));
        QCOMPARE(shortcutNoMatchTitle(QStringLiteral("warm")), QStringLiteral("No shortcuts match “warm”"));
        QCOMPARE(shortcutNoMatchAdd(QStringLiteral("warm")), QStringLiteral("Add “warm”"));
        QCOMPARE(kShortcutListRetryAttempts, 3);
        QCOMPARE(kShortcutRefreshTailPages, 40);
        QVERIFY(shortcutListAttemptMatches(2, 2));
        QVERIFY(!shortcutListAttemptMatches(2, 3));
        QVERIFY(!shortcutListAttemptsExhausted(2));
        QVERIFY(shortcutListAttemptsExhausted(3));
        QVERIFY(shortcutLoadAllContinues(19, true, false));
        QVERIFY(!shortcutLoadAllContinues(20, true, false));
        QVERIFY(!shortcutLoadAllContinues(1, true, true));
        QVERIFY(!shortcutLoadAllContinues(1, false, false));
        QVERIFY(shortcutRefreshNeedsTail(true, 80, 50));
        QVERIFY(!shortcutRefreshNeedsTail(true, 50, 50));
        QVERIFY(!shortcutRefreshNeedsTail(false, 80, 50));
    }

    void undoDeleteAndSelection() {
        ShortcutsModel model;
        model.installFirstPage(makePage({makeShortcut(QStringLiteral("a"), QStringLiteral("alpha one"), QStringLiteral("A"), true),
                                         makeShortcut(QStringLiteral("b"), QStringLiteral("beta two"), QStringLiteral("B"), true),
                                         makeShortcut(QStringLiteral("c"), QStringLiteral("gamma three"), QStringLiteral("C"), false)},
                                        QStringLiteral("next"), true, 2, 10));
        QCOMPARE(model.activeCount(), 2);
        QCOMPARE(model.activeLimit(), 10);
        QVERIFY(model.canCreate());
        model.setQuery(QStringLiteral("alpha"));
        QCOMPARE(model.visibleItems().size(), 1);
        QVERIFY(model.selectedId().isEmpty());
        model.setQuery(QString());
        model.select(QStringLiteral("b"));
        QVERIFY(model.deleteShortcut(QStringLiteral("b")));
        QVERIFY(model.isPendingDelete(QStringLiteral("b")));
        QVERIFY(model.isWaitingDelete(QStringLiteral("b")));
        QCOMPARE(model.selectedId(), QStringLiteral("c"));
        QCOMPARE(model.visibleItems().size(), 2);
        QCOMPARE(shortcutDeletedCopy(QStringLiteral("beta two")), QStringLiteral("Deleted “beta two”"));
        QVERIFY(model.canUndo());
        QVERIFY(!model.deleteShortcut(QStringLiteral("b")));
        QVERIFY(model.undoDelete(QStringLiteral("b")));
        QVERIFY(!model.isPendingDelete(QStringLiteral("b")));
        QVERIFY(model.visibleItems().size() == 3);
        QCOMPARE(model.selectedId(), QStringLiteral("b"));
        QVERIFY(!model.canUndo());

        model.select(QStringLiteral("b"));
        QVERIFY(model.deleteShortcut(QStringLiteral("b")));
        QVERIFY(model.startDeleteCommit(QStringLiteral("b")));
        QVERIFY(model.finishDelete(QStringLiteral("b"), true));
        QCOMPARE(model.allItems().size(), 2);
        QCOMPARE(model.activeCount(), 1);
        QCOMPARE(model.selectedId(), QStringLiteral("c"));

        model.select(QStringLiteral("c"));
        QVERIFY(model.deleteShortcut(QStringLiteral("c")));
        QVERIFY(model.startDeleteCommit(QStringLiteral("c")));
        QVERIFY(!model.finishDelete(QStringLiteral("c"), false));
        QVERIFY(!model.isPendingDelete(QStringLiteral("c")));
        QCOMPARE(model.visibleItems().size(), 2);
        QCOMPARE(model.lastDeleteError, QStringLiteral("We couldn’t delete “gamma three”. Try again."));
        QCOMPARE(model.selectedId(), QStringLiteral("a"));

        model.select(QStringLiteral("a"));
        QVERIFY(model.deleteShortcut(QStringLiteral("a"), false));
        QVERIFY(model.selectedId().isEmpty());
        model.undoDelete();
        QCOMPARE(model.selectedId(), QStringLiteral("a"));
        QVERIFY(model.deleteShortcut(QStringLiteral("a")));
        QCOMPARE(model.selectedId(), QStringLiteral("c"));
        const ShortcutPage flushed = model.flushPendingDeletes();
        QCOMPARE(flushed.shortcuts.size(), 1);
        QCOMPARE(flushed.shortcuts.at(0).id, QStringLiteral("a"));
        QVERIFY(!model.isWaitingDelete(QStringLiteral("a")));
        QVERIFY(model.finishDelete(QStringLiteral("a"), true));
        QCOMPARE(model.allItems().size(), 1);
        QCOMPARE(model.selectedId(), QStringLiteral("c"));

        model.setSaving(true, QStringLiteral("c"));
        QVERIFY(!model.deleteShortcut(QStringLiteral("c")));
        model.setSaving(false);
        model.setCounts(9, 10);
        QVERIFY(model.canCreate());
        model.setCounts(10, 10);
        QVERIFY(model.atLimit());
        QVERIFY(!model.canCreate());

        ShortcutItem created = makeShortcut(QStringLiteral("n"), QStringLiteral("new phrase"), QStringLiteral("New text"));
        model.applyCreate(created);
        QCOMPARE(model.allItems().at(0).id, QStringLiteral("n"));
        QCOMPARE(model.selectedId(), QStringLiteral("n"));
        QCOMPARE(model.activeCount(), 11);
        ShortcutItem edited = created;
        edited.replacement = QStringLiteral("Changed");
        QVERIFY(model.applyEdit(edited));
        QCOMPARE(model.shortcut(QStringLiteral("n"))->replacement, QStringLiteral("Changed"));
        model.setQuery(QStringLiteral("gamma"));
        model.applyCreate(makeShortcut(QStringLiteral("other"), QStringLiteral("different"), QStringLiteral("D")));
        QVERIFY(model.query().isEmpty());

        ShortcutsModel pending;
        pending.installFirstPage(makePage({makeShortcut(QStringLiteral("a"), QStringLiteral("alpha"), QStringLiteral("A")),
                                           makeShortcut(QStringLiteral("b"), QStringLiteral("beta"), QStringLiteral("B")),
                                           makeShortcut(QStringLiteral("c"), QStringLiteral("gamma"), QStringLiteral("C"))}));
        QVERIFY(pending.deleteShortcut(QStringLiteral("a")));
        QVERIFY(pending.deleteShortcut(QStringLiteral("b")));
        QVERIFY(pending.undoDelete());
        QVERIFY(pending.isPendingDelete(QStringLiteral("a")));
        QVERIFY(!pending.isPendingDelete(QStringLiteral("b")));
        QCOMPARE(pending.selectedId(), QStringLiteral("b"));

        ShortcutsModel refresh;
        refresh.installFirstPage(makePage({makeShortcut(QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("A")),
                                           makeShortcut(QStringLiteral("b"), QStringLiteral("b"), QStringLiteral("B")),
                                           makeShortcut(QStringLiteral("tail"), QStringLiteral("tail"), QStringLiteral("T"))},
                                          QStringLiteral("c2"), true, 3, 500));
        QVERIFY(!refresh.reconcileRefresh(makePage({makeShortcut(QStringLiteral("z"), QStringLiteral("z"), QStringLiteral("Z"))},
                                                   QStringLiteral("n1"), true),
                                          {makePage({makeShortcut(QStringLiteral("tail"), QStringLiteral("tail"), QStringLiteral("T"))})},
                                          false));
        QCOMPARE(refresh.allItems().size(), 3);
        QVERIFY(refresh.reconcileRefresh(makePage({makeShortcut(QStringLiteral("z"), QStringLiteral("z"), QStringLiteral("Z")),
                                                   makeShortcut(QStringLiteral("tail"), QStringLiteral("tail"), QStringLiteral("kept"))},
                                                  QStringLiteral("n1"), true),
                                         {makePage({makeShortcut(QStringLiteral("tail"), QStringLiteral("tail"), QStringLiteral("dup")),
                                                    makeShortcut(QStringLiteral("e"), QStringLiteral("e"), QStringLiteral("E"))},
                                                   QString(), false)},
                                         true));
        QStringList refreshed;
        for (const ShortcutItem &item : refresh.allItems())
            refreshed.append(item.id);
        QCOMPARE(refreshed, strings({QStringLiteral("z"), QStringLiteral("tail"), QStringLiteral("e")}));
        QVERIFY(!refresh.hasMore());
        QCOMPARE(refresh.activeCount(), 3);
    }

    void toolbarQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *toolbar = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsToolbar.qml"),
                                         {{QStringLiteral("query"), QStringLiteral("warm")},
                                          {QStringLiteral("matchCount"), 3},
                                          {QStringLiteral("activeCount"), 2},
                                          {QStringLiteral("activeLimit"), 500}},
                                         QSize(720, 88));
        QVERIFY(toolbar);
        QQuickWindow window;
        window.resize(720, 88);
        toolbar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        auto *search = findItem(toolbar, QStringLiteral("shortcutsSearch"));
        QVERIFY(search);
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Search shortcuts"));
        QCOMPARE(accessibleText(search, QAccessible::Name), QStringLiteral("Search shortcuts"));
        auto *searchLabel = findItem(toolbar, QStringLiteral("shortcutsSearchLabel"));
        QVERIFY(searchLabel && searchLabel->isVisible());
        const qreal labelBottom = searchLabel->mapToItem(toolbar, QPointF(0, searchLabel->height())).y();
        const qreal fieldTop = search->mapToItem(toolbar, QPointF(0, 0)).y();
        QVERIFY(labelBottom <= fieldTop);
        auto *count = findItem(toolbar, QStringLiteral("shortcutsMatchCount"));
        QVERIFY(count && count->isVisible());
        QCOMPARE(textOf(count), QStringLiteral("3 shortcuts"));
        auto *add = findItem(toolbar, QStringLiteral("shortcutsAddButton"));
        QVERIFY(add && add->isVisible());
        QVERIFY(add->property("enabled").toBool());
        QCOMPARE(accessibleText(add, QAccessible::Description), QStringLiteral("Add shortcut"));
        QSignalSpy addSpy(toolbar, SIGNAL(addRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          add->mapToScene(QPointF(add->width() / 2, add->height() / 2)).toPoint());
        QCOMPARE(addSpy.count(), 1);
        QSignalSpy querySpy(toolbar, SIGNAL(queryEdited(QString)));
        search->setProperty("text", QStringLiteral("warmx"));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(querySpy.count(), 1);
        QCOMPARE(querySpy.at(0).at(0).toString(), QStringLiteral("warmx"));

        toolbar->setProperty("activeCount", 500);
        toolbar->setProperty("activeLimit", 500);
        QTest::qWait(40);
        QVERIFY(!add->property("enabled").toBool());
        QCOMPARE(accessibleText(add, QAccessible::Description),
                 QStringLiteral("You have 500 shortcuts, the most Kivi keeps. Delete one to add another."));

        toolbar->setProperty("matchCount", 1);
        toolbar->setProperty("query", QStringLiteral("warm"));
        QTest::qWait(20);
        QCOMPARE(textOf(count), QStringLiteral("1 shortcut"));
        toolbar->setProperty("query", QString());
        QTest::qWait(20);
        QVERIFY(!count->isVisible());
        toolbar->setProperty("query", QStringLiteral("warm"));
        toolbar->setProperty("matchCount", 0);
        QTest::qWait(20);
        QVERIFY(!count->isVisible());
        toolbar->setProperty("activeCount", 1000);
        toolbar->setProperty("activeLimit", 1000);
        QTest::qWait(20);
        QCOMPARE(accessibleText(add, QAccessible::Description),
                 QStringLiteral("You have 1,000 shortcuts, the most Kivi keeps. Delete one to add another."));
        toolbar->setParentItem(nullptr);
        delete toolbar;
    }

    void rowQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVector<ShortcutHighlightSegment> triggerSegs =
            shortcutHighlightSegments(QStringLiteral("My sign-off"), QStringLiteral("sign"));
        const QVector<ShortcutHighlightSegment> previewSegs =
            shortcutHighlightSegments(QStringLiteral("Warm regards"), QStringLiteral("warm"));
        QVariantList triggerList;
        for (const ShortcutHighlightSegment &seg : triggerSegs)
            triggerList.append(QVariantMap{{QStringLiteral("text"), seg.text}, {QStringLiteral("match"), seg.match}});
        QVariantList previewList;
        for (const ShortcutHighlightSegment &seg : previewSegs)
            previewList.append(QVariantMap{{QStringLiteral("text"), seg.text}, {QStringLiteral("match"), seg.match}});
        const QVariantMap props{{QStringLiteral("shortcutId"), QStringLiteral("s1")},
                                {QStringLiteral("index"), 1},
                                {QStringLiteral("trigger"), QStringLiteral("My sign-off")},
                                {QStringLiteral("preview"), QStringLiteral("Warm regards")},
                                {QStringLiteral("activeShortcut"), false},
                                {QStringLiteral("selected"), true},
                                {QStringLiteral("query"), QStringLiteral("sign")},
                                {QStringLiteral("triggerSegments"), triggerList},
                                {QStringLiteral("previewSegments"), previewList},
                                {QStringLiteral("imported"), true}};
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsRow.qml"), props, QSize(720, 64));
        QVERIFY(row);
        QQuickWindow window;
        window.resize(720, 64);
        row->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        QCOMPARE(accessibleText(row, QAccessible::Name), QStringLiteral("My sign-off. Warm regards"));
        QCOMPARE(accessibleText(row, QAccessible::Description), QStringLiteral("Opens the shortcut to edit"));
        auto *number = findItem(row, QStringLiteral("shortcutsRowNumber"));
        QVERIFY(number);
        QCOMPARE(textOf(number), QStringLiteral("2."));
        auto *trigger = findItem(row, QStringLiteral("shortcutsRowTrigger"));
        QVERIFY(trigger);
        const QString triggerText = textOf(trigger);
        QVERIFY(triggerText.contains(QStringLiteral("My ")));
        QVERIFY(triggerText.contains(QStringLiteral("background-color: rgba(252,252,98,0.55)")));
        QVERIFY(triggerText.contains(QStringLiteral("sign")));
        QVERIFY(!triggerText.contains(QStringLiteral("<b>")));
        QCOMPARE(row->property("inactiveTooltip").toString(), QStringLiteral("Not in use"));
        QVERIFY(!findItem(row, QStringLiteral("shortcutsRowInactiveMark")));
        auto *imported = findItem(row, QStringLiteral("shortcutsRowImportedMark"));
        QVERIFY(imported && imported->isVisible());
        auto *menu = findItem(row, QStringLiteral("shortcutsRowMenu"));
        QVERIFY(menu);
        QSignalSpy clickSpy(row, SIGNAL(clicked(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 26));
        QCOMPARE(clickSpy.count(), 1);
        QCOMPARE(clickSpy.at(0).at(0).toString(), QStringLiteral("s1"));
        row->setProperty("spokenPreview", QStringLiteral("Warm regards,\nPranav"));
        row->setProperty("preview", QStringLiteral("…regards"));
        QTest::qWait(20);
        QCOMPARE(accessibleText(row, QAccessible::Name), QStringLiteral("My sign-off. Warm regards,\nPranav"));
        row->setWidth(900);
        QTest::qWait(40);
        QVERIFY(!row->property("stacked").toBool());
        auto *wideTrigger = findItem(row, QStringLiteral("shortcutsRowTrigger"));
        auto *widePreview = findItem(row, QStringLiteral("shortcutsRowPreview"));
        QVERIFY(wideTrigger && widePreview);
        QVERIFY(widePreview->x() > wideTrigger->x());
        row->setParentItem(nullptr);
        delete row;
    }

    void warmIsNotMarkedForSign() {
        const QVector<ShortcutHighlightSegment> ranges =
            shortcutHighlightSegments(QStringLiteral("Warm"), QStringLiteral("sign"));
        QVariantList previewList;
        for (const ShortcutHighlightSegment &segment : ranges) {
            QVERIFY(!segment.match);
            previewList.append(QVariantMap{{QStringLiteral("text"), segment.text},
                                           {QStringLiteral("match"), segment.match}});
        }

        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsRow.qml"),
                                     {{QStringLiteral("trigger"), QStringLiteral("my sign-off")},
                                      {QStringLiteral("preview"), QStringLiteral("Warm")},
                                      {QStringLiteral("query"), QStringLiteral("sign")},
                                      {QStringLiteral("previewSegments"), previewList}},
                                     QSize(720, 120));
        QVERIFY(row);
        auto *preview = findItem(row, QStringLiteral("shortcutsRowPreview"));
        QVERIFY(preview);
        const QString html = textOf(preview);
        QVERIFY(html.contains(QStringLiteral("Warm")));
        QVERIFY(!html.contains(QStringLiteral("background-color")));
        delete row;
    }

    void previewKeepsTheLineBreak() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsRow.qml"),
                                     {{QStringLiteral("preview"), QStringLiteral("Warm regards,\nPranav")}},
                                     QSize(720, 120));
        QVERIFY(row);
        auto *preview = findItem(row, QStringLiteral("shortcutsRowPreview"));
        QVERIFY(preview);
        QVERIFY(textOf(preview).contains(QStringLiteral("<br>")));
        delete row;
    }

    void rowGrowsPastASingleLine() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsRow.qml"),
                                     {{QStringLiteral("preview"), QStringLiteral("Warm regards,\nPranav")}},
                                     QSize(720, 120));
        QVERIFY(row);
        QQuickWindow window;
        window.resize(720, 120);
        row->setParentItem(window.contentItem());
        window.show();
        QTRY_VERIFY(row->implicitHeight() > 52);
        delete row;
    }

    void editorQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *editor = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsEditor.qml"),
                                        {{QStringLiteral("isNew"), false},
                                         {QStringLiteral("shortcutId"), QStringLiteral("s1")},
                                         {QStringLiteral("trigger"), QStringLiteral("my sign-off")},
                                         {QStringLiteral("replacement"), QStringLiteral("Warm regards,\nPranav")},
                                         {QStringLiteral("triggerNoteKind"), QStringLiteral("oneword")},
                                         {QStringLiteral("triggerNoteText"), QStringLiteral("Kivi will type this every time you say “my sign-off” on its own. Two or three words are safer.")},
                                         {QStringLiteral("replacementCountText"), QStringLiteral("15,500 of 16,000 characters")},
                                         {QStringLiteral("saveError"), QStringLiteral("We couldn’t save your changes. They’re still here, so try again.")},
                                         {QStringLiteral("canSave"), true}},
                                        QSize(540, 640));
        QVERIFY(editor);
        QQuickWindow window;
        window.resize(540, qMax(640, qCeil(editor->implicitHeight()) + 20));
        editor->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(80);
        auto *title = findItem(editor, QStringLiteral("shortcutsEditorTitle"));
        QVERIFY(title);
        QCOMPARE(textOf(title), QStringLiteral("my sign-off"));
        editor->setProperty("trigger", QStringLiteral("my   sign-off"));
        QCOMPARE(textOf(title), QStringLiteral("my sign-off"));
        editor->setProperty("trigger", QString(130, QLatin1Char('a')));
        QCOMPARE(textOf(title), QString(119, QLatin1Char('a')) + QStringLiteral("…"));
        editor->setProperty("trigger", QStringLiteral("my sign-off"));
        auto *phrase = findItem(editor, QStringLiteral("shortcutsPhraseField"));
        QVERIFY(phrase);
        QCOMPARE(phrase->property("placeholderText").toString(), QString());
        editor->setProperty("trigger", QString());
        QCOMPARE(phrase->property("placeholderText").toString(), QStringLiteral("my sign-off"));
        editor->setProperty("trigger", QStringLiteral("my sign-off"));
        QCOMPARE(accessibleText(phrase, QAccessible::Name), QStringLiteral("Phrase"));
        auto *textField = findItem(editor, QStringLiteral("shortcutsTextField"));
        QVERIFY(textField);
        QCOMPARE(textField->property("placeholderText").toString(), QString());
        editor->setProperty("replacement", QString());
        QCOMPARE(textField->property("placeholderText").toString(), QStringLiteral("Warm regards,\nPranav"));
        editor->setProperty("replacement", QStringLiteral("Warm regards,\nPranav"));
        QCOMPARE(accessibleText(textField, QAccessible::Name), QStringLiteral("Text"));
        QCOMPARE(textField->property("topPadding").toInt(), 8);
        QCOMPARE(textField->property("bottomPadding").toInt(), 8);
        QCOMPARE(textField->property("leftPadding").toInt(), 10);
        QCOMPARE(textField->property("rightPadding").toInt(), 10);
        QCOMPARE(textField->property("topInset").toInt(), 0);
        QCOMPARE(phrase->property("topPadding").toInt(), 8);
        QCOMPARE(phrase->property("leftPadding").toInt(), 10);
        auto *note = findItem(editor, QStringLiteral("shortcutsTriggerNote"));
        QVERIFY(note && note->isVisible());
        QVERIFY(textOf(note).contains(QStringLiteral("Two or three words are safer.")));
        auto *openDuplicate = findItem(editor, QStringLiteral("shortcutsOpenDuplicate"));
        QVERIFY(openDuplicate);
        QVERIFY(!openDuplicate->isVisible());
        auto *count = findItem(editor, QStringLiteral("shortcutsTextCount"));
        QVERIFY(count && count->isVisible());
        QCOMPARE(textOf(count), QStringLiteral("15,500 of 16,000 characters"));
        auto *error = findItem(editor, QStringLiteral("shortcutsSaveError"));
        QVERIFY(error && error->isVisible());
        auto *deleteButton = findItem(editor, QStringLiteral("shortcutsDeleteButton"));
        QVERIFY(deleteButton && deleteButton->isVisible());
        auto *saveButton = findItem(editor, QStringLiteral("shortcutsSaveButton"));
        QVERIFY(saveButton && saveButton->isVisible());
        QVERIFY(saveButton->property("enabled").toBool());
        auto *description = findItem(editor, QStringLiteral("shortcutsDescriptionField"));
        QVERIFY(description);
        QSignalSpy saveSpy(editor, SIGNAL(saveRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          saveButton->mapToScene(QPointF(saveButton->width() / 2, saveButton->height() / 2)).toPoint());
        QCOMPARE(saveSpy.count(), 1);

        editor->setProperty("triggerNoteKind", QStringLiteral("duplicate"));
        editor->setProperty("triggerNoteText", QStringLiteral("You already have “other phrase”."));
        QTest::qWait(30);
        QVERIFY(openDuplicate->isVisible());
        QSignalSpy dupSpy(editor, SIGNAL(openDuplicateRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          openDuplicate->mapToScene(QPointF(openDuplicate->width() / 2, openDuplicate->height() / 2)).toPoint());
        QCOMPARE(dupSpy.count(), 1);

        editor->setProperty("canSave", false);
        QTest::qWait(20);
        QVERIFY(!saveButton->property("enabled").toBool());
        editor->setProperty("isNew", true);
        editor->setProperty("triggerNoteKind", QStringLiteral("none"));
        editor->setProperty("triggerNoteText", QString());
        editor->setProperty("showDescription", false);
        QTest::qWait(30);
        QCOMPARE(textOf(saveButton), QStringLiteral("Add shortcut"));
        auto *deleteNew = findItem(editor, QStringLiteral("shortcutsDeleteButton"));
        QVERIFY(!deleteNew->isVisible());
        auto *descHidden = findItem(editor, QStringLiteral("shortcutsDescriptionField"));
        QVERIFY(descHidden);
        QVERIFY(!descHidden->isVisible());
        editor->setParentItem(nullptr);
        delete editor;
    }

    void toastAndCalloutQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *toast = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsUndoToast.qml"),
                                       {{QStringLiteral("message"), QStringLiteral("Deleted “my sign-off”")},
                                        {QStringLiteral("duration"), 30}},
                                       QSize(360, 48));
        QVERIFY(toast);
        QQuickWindow window;
        window.resize(360, 48);
        toast->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(30);
        auto *label = findItem(toast, QStringLiteral("shortcutsUndoToastText"));
        QVERIFY(label);
        QCOMPARE(textOf(label), QStringLiteral("Deleted “my sign-off”"));
        auto *undo = findItem(toast, QStringLiteral("shortcutsUndoButton"));
        QVERIFY(undo);
        QCOMPARE(accessibleText(undo, QAccessible::Name), QStringLiteral("Undo"));
        QSignalSpy undoSpy(toast, SIGNAL(undoRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          undo->mapToScene(QPointF(undo->width() / 2, undo->height() / 2)).toPoint());
        QCOMPARE(undoSpy.count(), 1);
        QVERIFY(!toast->isVisible());
        toast->setParentItem(nullptr);
        delete toast;

        QQuickItem *toastAuto = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsUndoToast.qml"),
                                           {{QStringLiteral("message"), QStringLiteral("Deleted “x”")},
                                            {QStringLiteral("duration"), 25}},
                                           QSize(360, 48));
        QVERIFY(toastAuto);
        QQuickWindow windowAuto;
        windowAuto.resize(360, 48);
        toastAuto->setParentItem(windowAuto.contentItem());
        windowAuto.show();
        QSignalSpy dismissedSpy(toastAuto, SIGNAL(dismissed()));
        QTest::qWait(80);
        QCOMPARE(dismissedSpy.count(), 1);
        QVERIFY(!toastAuto->isVisible());
        toastAuto->setParentItem(nullptr);
        delete toastAuto;

        QQuickItem *callout = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsAtLimitCallout.qml"),
                                         {{QStringLiteral("activeLimit"), 500}}, QSize(640, 48));
        QVERIFY(callout);
        auto *calloutText = findItem(callout, QStringLiteral("shortcutsAtLimitText"));
        QVERIFY(calloutText);
        QCOMPARE(textOf(calloutText),
                 QStringLiteral("You have 500 shortcuts, the most Kivi keeps. Delete one to add another."));
        QCOMPARE(accessibleText(callout, QAccessible::Name),
                 QStringLiteral("You have 500 shortcuts, the most Kivi keeps. Delete one to add another."));
        callout->setProperty("activeLimit", 1000);
        QCOMPARE(textOf(calloutText),
                 QStringLiteral("You have 1,000 shortcuts, the most Kivi keeps. Delete one to add another."));
        delete callout;

        QQuickItem *empty = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsEmptySearch.qml"),
                                       {{QStringLiteral("query"), QStringLiteral("warm")},
                                        {QStringLiteral("mode"), QStringLiteral("nomatch")}},
                                       QSize(640, 160));
        QVERIFY(empty);
        QCOMPARE(textOf(findItem(empty, QStringLiteral("shortcutsNoMatchTitle"))), shortcutNoMatchTitle(QStringLiteral("warm")));
        QCOMPARE(textOf(findItem(empty, QStringLiteral("shortcutsNoMatchSubtitle"))),
                 QStringLiteral("Check the spelling, or add it as a new shortcut."));
        auto *addMatch = findItem(empty, QStringLiteral("ShortcutsPage.NoMatchAdd"));
        QVERIFY(addMatch && addMatch->isVisible());
        QCOMPARE(textOf(addMatch), shortcutNoMatchAdd(QStringLiteral("warm")));
        QSignalSpy addMatchSpy(empty, SIGNAL(addRequested(QString)));
        QMetaObject::invokeMethod(addMatch, "clicked");
        QCOMPARE(addMatchSpy.count(), 1);
        QCOMPARE(addMatchSpy.at(0).at(0).toString(), QStringLiteral("warm"));
        empty->setProperty("atLimit", true);
        QVERIFY(!addMatch->isVisible());
        empty->setProperty("mode", QStringLiteral("failed"));
        auto *retry = findItem(empty, QStringLiteral("ShortcutsPage.LoadMoreRetry"));
        QVERIFY(retry && retry->isVisible());
        QCOMPARE(textOf(retry), QStringLiteral("Try again"));
        delete empty;

        QQuickItem *status = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsStatusLine.qml"),
                                        {{QStringLiteral("loading"), false}}, QSize(640, 40));
        QVERIFY(status);
        QCOMPARE(textOf(findItem(status, QStringLiteral("shortcutsStatusMessage"))), shortcutLoadMoreFailedCopy());
        auto *statusRetry = findItem(status, QStringLiteral("ShortcutsPage.LoadMoreRetry"));
        QVERIFY(statusRetry);
        QSignalSpy statusSpy(status, SIGNAL(retryRequested()));
        QMetaObject::invokeMethod(statusRetry, "clicked");
        QCOMPARE(statusSpy.count(), 1);
        status->setProperty("loading", true);
        QVERIFY(findItem(status, QStringLiteral("ShortcutsPage.LoadingMore")));
        delete status;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/shortcuts"));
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
                const bool saved = window.grabWindow().save(QStringLiteral("%1/shortcuts/%2-%3.png").arg(dir, name, mode));
                item->setParentItem(nullptr);
                delete item;
                return saved;
            };

            QQuickItem *toolbar = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsToolbar.qml"),
                                             {{QStringLiteral("query"), QStringLiteral("sign")},
                                              {QStringLiteral("matchCount"), 2},
                                              {QStringLiteral("activeCount"), 3},
                                              {QStringLiteral("activeLimit"), 500}}, QSize(720, 88));
            QVERIFY(toolbar);
            QVERIFY(grab(toolbar, QStringLiteral("ShortcutsToolbar"), 720, 88));

            QQuickItem *atLimit = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsAtLimitCallout.qml"),
                                             {{QStringLiteral("activeLimit"), 500}}, QSize(640, 48));
            QVERIFY(atLimit);
            QVERIFY(grab(atLimit, QStringLiteral("ShortcutsAtLimitCallout"), 640, 48));

            const QString rowQuery = QStringLiteral("sign");
            const QVector<ShortcutHighlightSegment> tSegs =
                shortcutHighlightSegments(QStringLiteral("My sign-off"), rowQuery);
            const QVector<ShortcutHighlightSegment> pSegs =
                shortcutHighlightSegments(QStringLiteral("Warm regards,\nPranav"), rowQuery);
            QVariantList tList, pList;
            for (const auto &seg : tSegs)
                tList.append(QVariantMap{{QStringLiteral("text"), seg.text}, {QStringLiteral("match"), seg.match}});
            for (const auto &seg : pSegs)
                pList.append(QVariantMap{{QStringLiteral("text"), seg.text}, {QStringLiteral("match"), seg.match}});
            QQuickItem *row = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsRow.qml"),
                                         {{QStringLiteral("shortcutId"), QStringLiteral("s1")},
                                          {QStringLiteral("index"), 0},
                                          {QStringLiteral("trigger"), QStringLiteral("My sign-off")},
                                          {QStringLiteral("preview"), QStringLiteral("Warm regards,\nPranav")},
                                          {QStringLiteral("query"), rowQuery},
                                          {QStringLiteral("activeShortcut"), true},
                                          {QStringLiteral("selected"), false},
                                          {QStringLiteral("triggerSegments"), tList},
                                          {QStringLiteral("previewSegments"), pList}},
                                         QSize(720, 96));
            QVERIFY(row);
            const int rowHeight = qMax(96, qCeil(row->implicitHeight()));
            row->setHeight(rowHeight);
            QVERIFY(grab(row, QStringLiteral("ShortcutsRow"), 720, rowHeight));

            QQuickItem *editor = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsEditor.qml"),
                                            {{QStringLiteral("isNew"), false},
                                             {QStringLiteral("trigger"), QStringLiteral("my letter sign-off")},
                                             {QStringLiteral("replacement"), QStringLiteral("Best wishes,\nPranav")},
                                             {QStringLiteral("triggerNoteKind"), QStringLiteral("oneword")},
                                             {QStringLiteral("triggerNoteText"), QStringLiteral("Kivi will type this every time you say “my sign-off” on its own. Two or three words are safer.")},
                                             {QStringLiteral("replacementCountText"), QStringLiteral("15,500 of 16,000 characters")},
                                             {QStringLiteral("canSave"), true}},
                                            QSize(540, 640));
            QVERIFY(editor);
            {
                QQuickWindow window;
                window.resize(540, 640);
                window.setColor(theme.background());
                editor->setParentItem(createThemedHost(engine, window.contentItem(), 540, 640));
                window.show();
                QTest::qWait(100);
                const int h = qMax(640, qCeil(editor->implicitHeight()));
                window.resize(540, h);
                editor->setHeight(h);
                QTest::qWait(60);
                QVERIFY(window.grabWindow().save(QStringLiteral("%1/shortcuts/ShortcutsEditor-%2.png").arg(dir, mode)));
                editor->setParentItem(nullptr);
                delete editor;
            }

            QQuickItem *toast = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsUndoToast.qml"),
                                           {{QStringLiteral("message"), QStringLiteral("Deleted “my sign-off”")}},
                                           QSize(360, 48));
            QVERIFY(toast);
            QVERIFY(grab(toast, QStringLiteral("ShortcutsUndoToast"), 360, 48));

            QQuickItem *empty = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsEmptySearch.qml"),
                                           {{QStringLiteral("query"), QStringLiteral("sign")},
                                            {QStringLiteral("mode"), QStringLiteral("nomatch")}},
                                           QSize(640, 180));
            QVERIFY(empty);
            QVERIFY(grab(empty, QStringLiteral("ShortcutsEmptySearch"), 640, 180));

            QQuickItem *status = createItem(engine, QStringLiteral("qrc:/shortcuts/ShortcutsStatusLine.qml"),
                                            {{QStringLiteral("message"), QStringLiteral("We couldn’t load more shortcuts.")}},
                                            QSize(640, 40));
            QVERIFY(status);
            QVERIFY(grab(status, QStringLiteral("ShortcutsStatusLine"), 640, 40));
        }
    }
};

QTEST_MAIN(ShortcutsFeatureTests)
#include "shortcuts_feature_tests.moc"
