// Dictionary search, categories, sorting, shared badges and the read-only card.

#include "account/dictionary_filter.h"
#include "account/memory_guard.h"
#include "ui/theme.h"

#include <QAccessible>

#include <QDir>
#include <QtMath>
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
#include <QtTest>

#include <initializer_list>

using namespace Kivi;

namespace {

QJsonObject makeForest() {
    const QJsonObject everywhere{
        {QStringLiteral("id"), QStringLiteral("scope-everywhere")},
        {QStringLiteral("scope_type"), QStringLiteral("everywhere")},
        {QStringLiteral("display_name"), QStringLiteral("Everywhere")},
    };
    const QJsonObject personalChild{
        {QStringLiteral("id"), QStringLiteral("scope-personal")},
        {QStringLiteral("scope_type"), QStringLiteral("personal")},
        {QStringLiteral("ancestor_scope_node_ids"), QJsonArray{QStringLiteral("scope-everywhere")}},
        {QStringLiteral("display_name"), QStringLiteral("Personal")},
    };
    const QJsonObject team{
        {QStringLiteral("id"), QStringLiteral("scope-team")},
        {QStringLiteral("scope_type"), QStringLiteral("org")},
        {QStringLiteral("ancestor_scope_node_ids"), QJsonArray{}},
        {QStringLiteral("display_name"), QStringLiteral("Acme team")},
    };

    auto node = [](const QString &id, const QString &word, const QString &note, const QString &origin,
                   const QString &created, const QJsonArray &scopes, const QString &state = QStringLiteral("active")) {
        return QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("canonical_words"), word},
            {QStringLiteral("description"), note},
            {QStringLiteral("origin"), origin},
            {QStringLiteral("created_at"), created},
            {QStringLiteral("state"), state},
            {QStringLiteral("kind"), QStringLiteral("term")},
            {QStringLiteral("scopes"), scopes},
        };
    };
    auto alias = [](const QString &id, const QString &form, const QString &source = QStringLiteral("user"),
                    const QString &state = QStringLiteral("active")) {
        return QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("heard_form"), form},
            {QStringLiteral("alias_source"), source},
            {QStringLiteral("state"), state},
        };
    };
    auto tree = [](const QJsonObject &n, const QJsonArray &aliases, const QJsonArray &children = {}) {
        return QJsonObject{{QStringLiteral("node"), n}, {QStringLiteral("aliases"), aliases},
                           {QStringLiteral("children"), children}};
    };

    const QJsonObject namma = node(QStringLiteral("w1"), QStringLiteral("Namma Metro"),
                                   QStringLiteral("Bengaluru metro"), QStringLiteral("manual"),
                                   QStringLiteral("2026-12-20T10:00:00Z"),
                                   QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-personal")}}});
    const QJsonObject riya = node(QStringLiteral("w2"), QStringLiteral("Rhea"),
                                  QStringLiteral("my teammate"), QStringLiteral("kivi"),
                                  QStringLiteral("2026-12-24T08:00:00Z"),
                                  QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}});
    const QJsonObject item2 = node(QStringLiteral("w3"), QStringLiteral("Item 2"),
                                   QStringLiteral("second"), QStringLiteral("kivi"),
                                   QStringLiteral("2026-12-10T08:00:00Z"),
                                   QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}});
    const QJsonObject item10 = node(QStringLiteral("w4"), QStringLiteral("item 10"),
                                    QStringLiteral("tenth"), QStringLiteral("manual"),
                                    QStringLiteral("2026-12-11T08:00:00Z"),
                                    QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}});
    const QJsonObject teamTerm = node(QStringLiteral("w5"), QStringLiteral("Canon"),
                                      QStringLiteral("team writing guide"), QStringLiteral("manual"),
                                      QStringLiteral("2026-12-12T08:00:00Z"),
                                      QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-team")}}});
    const QJsonObject inactive = node(QStringLiteral("w6"), QStringLiteral("Gone"), {}, QStringLiteral("manual"),
                                      QStringLiteral("2026-12-01T08:00:00Z"),
                                      QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}},
                                      QStringLiteral("forgotten"));
    const QJsonObject child = node(QStringLiteral("w7"), QStringLiteral("Zürich"),
                                   QStringLiteral("city"), QStringLiteral("manual"),
                                   QStringLiteral("2026-12-13T08:00:00Z"),
                                   QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}});

    const QJsonArray trees{
        tree(namma, QJsonArray{alias(QStringLiteral("a1"), QStringLiteral("nama metro")),
                               alias(QStringLiteral("a2"), QStringLiteral("Namma metro")),
                               alias(QStringLiteral("a3"), QStringLiteral("gen"), QStringLiteral("generated")),
                               alias(QStringLiteral("a4"), QStringLiteral("old"), QStringLiteral("user"), QStringLiteral("removed"))}),
        tree(riya, QJsonArray{alias(QStringLiteral("b1"), QStringLiteral("Riya")),
                              alias(QStringLiteral("b2"), QStringLiteral("Ria"))},
             QJsonArray{tree(child, QJsonArray{alias(QStringLiteral("c1"), QStringLiteral("zurich"))})}),
        tree(item2, QJsonArray{}),
        tree(item10, QJsonArray{}),
        tree(teamTerm, QJsonArray{alias(QStringLiteral("t1"), QStringLiteral("cannon"))}),
        tree(inactive, QJsonArray{}),
    };

    const QJsonObject metadata{
        {QStringLiteral("version"), 1},
        {QStringLiteral("terms"), QJsonArray{
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w1")},
                        {QStringLiteral("categories"), QJsonArray{QStringLiteral("places")}},
                        {QStringLiteral("usage_count"), 5}, {QStringLiteral("labels_editable"), true}},
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w2")},
                        {QStringLiteral("categories"), QJsonArray{QStringLiteral("people")}},
                        {QStringLiteral("usage_count"), 9}, {QStringLiteral("labels_editable"), true}},
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w3")},
                        {QStringLiteral("categories"), QJsonArray{QStringLiteral("technical_terms")}},
                        {QStringLiteral("usage_count"), 1}, {QStringLiteral("labels_editable"), true}},
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w4")},
                        {QStringLiteral("categories"), QJsonArray{}}, {QStringLiteral("usage_count"), 5},
                        {QStringLiteral("labels_editable"), true}},
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w5")},
                        {QStringLiteral("categories"), QJsonArray{QStringLiteral("entities")}},
                        {QStringLiteral("usage_count"), 2}, {QStringLiteral("labels_editable"), false}},
            QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w7")},
                        {QStringLiteral("categories"), QJsonArray{QStringLiteral("places")}},
                        {QStringLiteral("usage_count"), 0}, {QStringLiteral("labels_editable"), true}},
        }},
    };

    return QJsonObject{
        {QStringLiteral("scope_catalog"), QJsonArray{everywhere, personalChild, team}},
        {QStringLiteral("trees"), trees},
        {QStringLiteral("dictionary_metadata"), metadata},
    };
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

QStringList strings(std::initializer_list<QString> values) {
    return QStringList(values);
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

} // namespace

class DictionaryFeatureTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void foldAndCategories() {
        QCOMPARE(foldDictionaryText(QStringLiteral("Café  ’quoted’")), QStringLiteral("cafe  'quoted'"));
        QCOMPARE(foldDictionaryText(QStringLiteral("ZÜRICH")), QStringLiteral("zurich"));
        QCOMPARE(dictionaryCategoryLabel(QStringLiteral("slang_and_acronyms")), QStringLiteral("Shorthand & phrases"));
        QCOMPARE(dictionaryCategoryLabel(QStringLiteral("technical_terms")), QStringLiteral("Specialist terms"));
        QCOMPARE(dictionaryCategoryAbout(QStringLiteral("other")),
                 QStringLiteral("Terms that don’t fit in any particular category."));
        QCOMPARE(normalizedDictionaryCategories({}), strings({QStringLiteral("other")}));
        QCOMPARE(normalizedDictionaryCategories({QStringLiteral("other")}), strings({QStringLiteral("other")}));
        QCOMPARE(storedDictionaryCategories({QStringLiteral("people"), QStringLiteral("people"),
                                             QStringLiteral("other")}),
                 strings({QStringLiteral("people")}));
        QCOMPARE(dictionaryCategoryMenu().size(), 7);
    }

    void flattenAndBadges() {
        const QJsonObject forest = makeForest();
        QVERIFY(dictionaryMetadataAvailable(forest));
        const QVector<DictionaryItem> items = dictionaryItems(forest, {QStringLiteral("w4")});
        QCOMPARE(items.size(), 6);
        const DictionaryItem *namma = nullptr;
        const DictionaryItem *tea = nullptr;
        const DictionaryItem *zurich = nullptr;
        const DictionaryItem *canon = nullptr;
        for (const DictionaryItem &item : items) {
            if (item.id == QLatin1String("w1"))
                namma = &item;
            if (item.id == QLatin1String("w5"))
                canon = &item;
            if (item.id == QLatin1String("w7"))
                zurich = &item;
            if (item.id == QLatin1String("w2"))
                tea = &item;
            QVERIFY(item.id != QLatin1String("w6"));
        }
        QVERIFY(namma && tea && canon && zurich);
        QCOMPARE(namma->forms, strings({QStringLiteral("nama metro"), QStringLiteral("Namma metro")}));
        QCOMPARE(namma->categories, strings({QStringLiteral("places")}));
        QVERIFY(!namma->readOnly);
        QVERIFY(namma->taught());
        QCOMPARE(namma->usage, 5);
        QVERIFY(canon->readOnly);
        QVERIFY(!canon->labelsEditable);
        QCOMPARE(canon->scopeNames, strings({QStringLiteral("Acme team")}));
        QCOMPARE(tea->origin, QStringLiteral("kivi"));
        QVERIFY(tea->learned());
        QVERIFY(zurich->addedAt.isValid());
        QCOMPARE(zurich->forms, strings({QStringLiteral("zurich")}));
        const DictionaryItem *item10 = nullptr;
        for (const DictionaryItem &item : items)
            if (item.id == QLatin1String("w4")) {
                item10 = &item;
                QVERIFY(item.imported);
            }
        QVERIFY(item10);
        QCOMPARE(item10->categories, strings({QStringLiteral("other")}));
        QCOMPARE(dictionaryItems(QJsonObject{}).size(), 0);
    }

    void missingOrBadMetadata() {
        QJsonObject forest = makeForest();
        forest.remove(QStringLiteral("dictionary_metadata"));
        QVERIFY(!dictionaryMetadataAvailable(forest));
        QVector<DictionaryItem> items = dictionaryItems(forest);
        QCOMPARE(items.size(), 6);
        bool found = false;
        for (const DictionaryItem &item : items)
            if (item.id == QLatin1String("w2")) {
                found = true;
                QVERIFY(item.labelsEditable);
                QCOMPARE(item.categories, strings({QStringLiteral("other")}));
            }
        QVERIFY(found);
        forest.insert(QStringLiteral("dictionary_metadata"), QJsonObject{{QStringLiteral("version"), 2}});
        QVERIFY(!dictionaryMetadataAvailable(forest));
        items = dictionaryItems(forest);
        for (const DictionaryItem &item : items)
            QVERIFY(!item.labelsEditable);
        QCOMPARE(effectiveDictionaryOrder(QStringLiteral("frequent"), false), QStringLiteral("recent"));
        QCOMPARE(effectiveDictionaryOrder(QStringLiteral("frequent"), true), QStringLiteral("frequent"));
        QCOMPARE(effectiveDictionaryOrder(QStringLiteral("alphabetical"), false), QStringLiteral("alphabetical"));
        QCOMPARE(effectiveDictionaryOrder(QStringLiteral("taught"), false), QStringLiteral("recent"));
        QCOMPARE(effectiveDictionaryOrder(QStringLiteral("learned"), false), QStringLiteral("recent"));
    }

    void queryAndCounts() {
        const QVector<DictionaryItem> items = dictionaryItems(makeForest());
        DictionaryFilter filter;
        filter.query = QStringLiteral("nama");
        auto result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.size(), 1);
        QCOMPARE(result.rows.at(0).id, QStringLiteral("w1"));
        QCOMPARE(result.all, 1);

        filter.query = QStringLiteral("metro bengaluru");
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.size(), 1);

        filter.query = QStringLiteral("ZURICH");
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.size(), 1);
        QCOMPARE(result.rows.at(0).id, QStringLiteral("w7"));

        filter.query = QStringLiteral("places");
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.all, 2);

        filter.query.clear();
        filter.categories = {QStringLiteral("people"), QStringLiteral("technical_terms")};
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.all, 6);
        QCOMPARE(result.categoryCounts.value(QStringLiteral("places")), 2);
        QCOMPARE(result.categoryCounts.value(QStringLiteral("other")), 1);
        QCOMPARE(result.rows.size(), 2);
        QVERIFY(result.rows.at(0).id == QLatin1String("w2") || result.rows.at(1).id == QLatin1String("w2"));
        QVERIFY(result.rows.at(0).id == QLatin1String("w3") || result.rows.at(1).id == QLatin1String("w3"));
    }

    void sortOrders() {
        const QVector<DictionaryItem> items = dictionaryItems(makeForest());
        DictionaryFilter filter;
        filter.order = QStringLiteral("alphabetical");
        auto result = applyDictionaryFilter(items, filter);
        QStringList terms;
        for (const DictionaryItem &item : result.rows)
            terms.append(item.term);
        QCOMPARE(terms, strings({QStringLiteral("Canon"), QStringLiteral("Item 2"), QStringLiteral("item 10"),
                                     QStringLiteral("Namma Metro"), QStringLiteral("Rhea"), QStringLiteral("Zürich")}));

        filter.order = QStringLiteral("frequent");
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.at(0).id, QStringLiteral("w2"));
        QCOMPARE(result.rows.at(1).id, QStringLiteral("w1"));
        QCOMPARE(result.rows.at(2).id, QStringLiteral("w4"));
        QCOMPARE(result.rows.at(3).id, QStringLiteral("w5"));
        QCOMPARE(result.rows.at(4).id, QStringLiteral("w3"));

        filter.order = QStringLiteral("recent");
        result = applyDictionaryFilter(items, filter);
        QStringList ids;
        for (const DictionaryItem &item : result.rows)
            ids.append(item.id);
        QCOMPARE(ids, strings({QStringLiteral("w2"), QStringLiteral("w1"), QStringLiteral("w7"),
                                   QStringLiteral("w5"), QStringLiteral("w4"), QStringLiteral("w3")}));

        filter.order = QStringLiteral("taught");
        result = applyDictionaryFilter(items, filter);
        for (const DictionaryItem &item : result.rows)
            QVERIFY(item.taught());
        QCOMPARE(result.rows.size(), 4);

        filter.order = QStringLiteral("learned");
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.size(), 2);

        filter.order = QStringLiteral("frequent");
        filter.metadataAvailable = false;
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.at(0).id, QStringLiteral("w2"));
        filter.metadataAvailable = true;
        result = applyDictionaryFilter(items, filter);
        QCOMPARE(result.rows.at(0).id, QStringLiteral("w2"));
        QCOMPARE(dictionaryOrderTitle(QStringLiteral("alphabetical")), QStringLiteral("A–Z"));
        QCOMPARE(dictionaryOrderTitle(QStringLiteral("bogus")), QStringLiteral("Recently added"));
        QVERIFY(dictionaryOrderNeedsMetadata(QStringLiteral("frequent")));
        QVERIFY(!dictionaryOrderNeedsMetadata(QStringLiteral("recent")));
    }

    void emptyStatesAndRowView() {
        auto state = dictionaryEmptyState(QStringLiteral("fama"), true, 0);
        QVERIFY(state.visible);
        QCOMPARE(state.title, QStringLiteral("No matching words"));
        QCOMPARE(state.subtitle, QStringLiteral("Nothing matches “fama”. Try a wrong form or part of the word."));
        QCOMPARE(state.actionLabel, QStringLiteral("Clear search"));
        QCOMPARE(state.action, QStringLiteral("clearSearch"));
        state = dictionaryEmptyState(QString(), true, 0);
        QCOMPARE(state.subtitle, QStringLiteral("Nothing in these categories yet."));
        QCOMPARE(state.actionLabel, QStringLiteral("Show all words"));
        QCOMPARE(state.action, QStringLiteral("clearCategories"));
        QVERIFY(!dictionaryEmptyState(QString(), true, 2).visible);

        QJsonObject forest = makeForest();
        // add more forms to w1 for chip overflow
        QJsonArray trees = forest.value(QStringLiteral("trees")).toArray();
        QJsonObject first = trees.at(0).toObject();
        QJsonArray aliases = first.value(QStringLiteral("aliases")).toArray();
        for (const QString &form : {QStringLiteral("form3"), QStringLiteral("form4"), QStringLiteral("form5")})
            aliases.append(QJsonObject{{QStringLiteral("id"), form}, {QStringLiteral("heard_form"), form},
                                       {QStringLiteral("alias_source"), QStringLiteral("user")}});
        first.insert(QStringLiteral("aliases"), aliases);
        trees[0] = first;
        forest.insert(QStringLiteral("trees"), trees);
        const QVector<DictionaryItem> items = dictionaryItems(forest, strings({QStringLiteral("w4")}));
        DictionaryRowView view;
        for (const DictionaryItem &item : items) {
            if (item.id == QLatin1String("w1"))
                view = dictionaryRowView(item);
        }
        QCOMPARE(view.chips.size(), 4);
        QCOMPARE(view.overflow, 1);
        QCOMPARE(view.leadLabel, QStringLiteral("Places"));
        QCOMPARE(view.categoriesTooltip, QStringLiteral("Places"));
        QVERIFY(!view.learned);
        QVERIFY(!view.readOnly);
        QCOMPARE(view.helpText, QStringLiteral("Opens this term to edit"));

        for (const DictionaryItem &item : items) {
            if (item.id == QLatin1String("w2")) {
                const DictionaryRowView tea = dictionaryRowView(item);
                QVERIFY(tea.learned);
                QVERIFY(tea.spokenLabel.contains(QStringLiteral("Wrong forms: Riya, Ria")));
                QVERIFY(tea.spokenLabel.contains(QStringLiteral("Learned by Kivi")));
                QVERIFY(tea.spokenLabel.endsWith(QStringLiteral("Learned by Kivi")));
            }
            if (item.id == QLatin1String("w5")) {
                const DictionaryRowView team = dictionaryRowView(item);
                QVERIFY(team.readOnly);
                QVERIFY(team.spokenLabel.contains(QStringLiteral("Team term")));
                QVERIFY(team.spokenLabel.contains(QStringLiteral("Taught by you")));
                QCOMPARE(team.helpText, QStringLiteral("Opens this team term"));
            }
            if (item.id == QLatin1String("w4")) {
                const DictionaryRowView imported = dictionaryRowView(item);
                QVERIFY(imported.imported);
                QVERIFY(imported.spokenLabel.contains(QStringLiteral("Imported from Wispr Flow")));
            }
        }
    }

    void memoryGuard() {
        const QJsonObject forest = makeForest();
        const QStringList personal = personalScopeIds(forest);
        QVERIFY(personal.contains(QStringLiteral("scope-everywhere")));
        QVERIFY(personal.contains(QStringLiteral("scope-personal")));
        QVERIFY(!personal.contains(QStringLiteral("scope-team")));
        QVERIFY(memoryTermIsReadOnly(forest, QStringLiteral("w5")));
        QVERIFY(!memoryTermIsReadOnly(forest, QStringLiteral("w1")));
        for (const QString &op : {QStringLiteral("edit"), QStringLiteral("delete"), QStringLiteral("alias"),
                                  QStringLiteral("learning"), QStringLiteral("restore")}) {
            const MemoryGuardResult rejected = checkMemoryMutation(forest, QStringLiteral("w5"), op);
            QVERIFY(!rejected.allowed);
            QCOMPARE(rejected.error, QStringLiteral("Your team shares this term. You can’t change it here."));
            const MemoryGuardResult allowed = checkMemoryMutation(forest, QStringLiteral("w1"), op);
            QVERIFY(allowed.allowed);
            QVERIFY(allowed.error.isEmpty());
        }
        const MemoryGuardResult missing = checkMemoryMutation(forest, QStringLiteral("nope"), QStringLiteral("edit"));
        QVERIFY(!missing.allowed);
        QCOMPARE(missing.error, QStringLiteral("The term no longer exists."));
    }

    void toolbarQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap counts{{QStringLiteral("people"), 3}, {QStringLiteral("places"), 2}};
        QQuickItem *toolbar = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryToolbar.qml"),
                                         {{QStringLiteral("query"), QStringLiteral("nam")},
                                          {QStringLiteral("order"), QStringLiteral("frequent")},
                                          {QStringLiteral("categoryCounts"), counts},
                                          {QStringLiteral("selectedCategories"), strings({QStringLiteral("people")})},
                                          {QStringLiteral("categoriesOpen"), true}},
                                         QSize(900, 120));
        QVERIFY(toolbar);
        QQuickWindow window;
        window.resize(900, 120);
        toolbar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);

        auto *search = findItem(toolbar, QStringLiteral("dictionarySearch"));
        QVERIFY(search);
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Search words"));
        QCOMPARE(accessibleText(search, QAccessible::Name), QStringLiteral("Search dictionary"));

        auto *sort = findItem(toolbar, QStringLiteral("dictionarySortPill"));
        QVERIFY(sort);
        QVERIFY(textOf(sort).contains(QStringLiteral("Frequently used")));

        auto *allWords = findItem(toolbar, QStringLiteral("dictionaryAllWords"));
        QVERIFY(allWords);
        QCOMPARE(textOf(allWords), QStringLiteral("All words"));
        QSignalSpy allSpy(toolbar, SIGNAL(allWordsRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          allWords->mapToScene(QPointF(allWords->width() / 2, allWords->height() / 2)).toPoint());
        QCOMPARE(allSpy.count(), 1);

        auto *toggle = findItem(toolbar, QStringLiteral("dictionaryCategoriesToggle"));
        QVERIFY(toggle);
        QCOMPARE(textOf(toggle), QStringLiteral("Hide categories"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint());
        QVERIFY(!toolbar->property("categoriesOpen").toBool());

        toolbar->setProperty("categoriesOpen", true);
        QTest::qWait(20);
        auto *pill = findItem(toolbar, QStringLiteral("dictionaryCategoryPill_people"));
        QVERIFY(pill);
        QSignalSpy catSpy(toolbar, SIGNAL(categoryToggled(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          pill->mapToScene(QPointF(pill->width() / 2, pill->height() / 2)).toPoint());
        QCOMPARE(catSpy.count(), 1);
        QCOMPARE(catSpy.at(0).at(0).toString(), QStringLiteral("people"));
        auto *pill2 = findItem(toolbar, QStringLiteral("dictionaryCategoryPill_places"));
        QVERIFY(pill2);
        QVERIFY(pill2->property("implicitWidth").toReal() > 30);

        toolbar->setParentItem(nullptr);
        delete toolbar;
    }

    void rowQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap row{{QStringLiteral("id"), QStringLiteral("w1")},
                              {QStringLiteral("term"), QStringLiteral("Namma Metro")},
                              {QStringLiteral("leadCategory"), QStringLiteral("places")},
                              {QStringLiteral("leadLabel"), QStringLiteral("Places")},
                              {QStringLiteral("categoriesTooltip"), QStringLiteral("Places")},
                              {QStringLiteral("chips"), strings({QStringLiteral("nama metro"), QStringLiteral("Namma metro")})},
                              {QStringLiteral("overflow"), 2},
                              {QStringLiteral("learned"), true},
                              {QStringLiteral("readOnly"), true},
                              {QStringLiteral("imported"), true},
                              {QStringLiteral("spokenLabel"), QStringLiteral("Namma Metro. Wrong forms: nama metro. Places. Team term")},
                              {QStringLiteral("helpText"), QStringLiteral("Opens this team term")}};
        QQuickItem *rowItem = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryRow.qml"),
                                         {{QStringLiteral("row"), row}, {QStringLiteral("selected"), false}},
                                         QSize(560, 74));
        QVERIFY(rowItem);
        QQuickWindow window;
        window.resize(560, 74);
        rowItem->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        QCOMPARE(rowItem->property("implicitHeight").toReal(), 74.0);
        auto *term = findItem(rowItem, QStringLiteral("dictionaryRowTerm"));
        QVERIFY(term);
        QCOMPARE(textOf(term), QStringLiteral("Namma Metro"));
        QCOMPARE(accessibleText(rowItem, QAccessible::Name),
                 QStringLiteral("Namma Metro. Wrong forms: nama metro. Places. Team term"));
        QCOMPARE(accessibleText(rowItem, QAccessible::Description), QStringLiteral("Opens this team term"));
        auto *more = findItem(rowItem, QStringLiteral("dictionaryRowFormsMore"));
        QVERIFY(more);
        QCOMPARE(textOf(more), QStringLiteral("+2"));
        auto *learned = findItem(rowItem, QStringLiteral("dictionaryLearnedMark"));
        QVERIFY(learned);
        QVERIFY(learned->isVisible());
        auto *team = findItem(rowItem, QStringLiteral("dictionaryTeamMark"));
        QVERIFY(team && team->isVisible());
        auto *imported = findItem(rowItem, QStringLiteral("dictionaryImportedMark"));
        QVERIFY(imported && imported->isVisible());
        QSignalSpy clickSpy(rowItem, SIGNAL(clicked(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 37));
        QCOMPARE(clickSpy.count(), 1);
        QCOMPARE(clickSpy.at(0).at(0).toString(), QStringLiteral("w1"));
        rowItem->setParentItem(nullptr);
        delete rowItem;
    }

    void readOnlyCardQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap item{{QStringLiteral("id"), QStringLiteral("w5")},
                               {QStringLiteral("term"), QStringLiteral("Canon")},
                               {QStringLiteral("note"), QStringLiteral("team writing guide")},
                               {QStringLiteral("forms"), strings({QStringLiteral("cannon")})},
                               {QStringLiteral("categories"), strings({QStringLiteral("entities")})},
                               {QStringLiteral("labelsEditable"), false}};
        QQuickItem *card = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryReadOnlyCard.qml"),
                                      {{QStringLiteral("item"), item}}, QSize(352, 640));
        QVERIFY(card);
        QQuickWindow window;
        window.resize(352, 640);
        card->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        auto *title = findItem(card, QStringLiteral("dictionaryCardTitle"));
        QVERIFY(title);
        QCOMPARE(textOf(title), QStringLiteral("Team phrase"));
        auto *notice = findItem(card, QStringLiteral("dictionaryCardNoticeText"));
        QVERIFY(notice);
        QCOMPARE(textOf(notice), QStringLiteral("Your team shares this term. You can’t change it here."));
        auto *close = findItem(card, QStringLiteral("dictionaryCardClose"));
        QVERIFY(close);
        QCOMPARE(accessibleText(close, QAccessible::Name), QStringLiteral("Close"));
        auto *termField = findItem(card, QStringLiteral("dictionaryTermField"));
        QVERIFY(termField);
        QVERIFY(termField->property("readOnly").toBool());
        QVERIFY(!termField->property("enabled").toBool());
        auto *categories = findItem(card, QStringLiteral("dictionaryCardCategories"));
        QVERIFY(categories);
        QVERIFY(!categories->property("enabled").toBool());
        auto *unavailable = findItem(card, QStringLiteral("dictionaryCategoriesUnavailable"));
        QVERIFY(unavailable && unavailable->isVisible());
        QCOMPARE(textOf(unavailable), QStringLiteral("Categories aren’t available right now."));
        QSignalSpy closeSpy(card, SIGNAL(closeRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QCOMPARE(closeSpy.count(), 1);
        card->setParentItem(nullptr);
        delete card;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/dictionary"));
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QTemporaryDir themeDir;
            Theme theme(themeDir.path());
            theme.setAppearance(mode);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
            const QVariantMap counts{{QStringLiteral("people"), 3}, {QStringLiteral("places"), 2},
                                     {QStringLiteral("entities"), 1}};
            QQuickItem *toolbar = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryToolbar.qml"),
                                             {{QStringLiteral("query"), QStringLiteral("nama")},
                                              {QStringLiteral("order"), QStringLiteral("recent")},
                                              {QStringLiteral("categoryCounts"), counts},
                                              {QStringLiteral("selectedCategories"), strings({QStringLiteral("places")})},
                                              {QStringLiteral("categoriesOpen"), true}},
                                             QSize(900, 110));
            QVERIFY(toolbar);
            QQuickWindow window;
            window.resize(900, 110);
            window.setColor(theme.background());
            toolbar->setParentItem(createThemedHost(engine, window.contentItem(), 900, 110));
            window.show();
            QTest::qWait(100);
            QVERIFY(window.grabWindow().save(QStringLiteral("%1/dictionary/DictionaryToolbar-%2.png").arg(dir, mode)));

            const QVariantMap row{{QStringLiteral("id"), QStringLiteral("w1")},
                                  {QStringLiteral("term"), QStringLiteral("Namma Metro")},
                                  {QStringLiteral("leadCategory"), QStringLiteral("places")},
                                  {QStringLiteral("leadLabel"), QStringLiteral("Places")},
                                  {QStringLiteral("categoriesTooltip"), QStringLiteral("Places")},
                                  {QStringLiteral("chips"), strings({QStringLiteral("nama metro"), QStringLiteral("Namma metro"), QStringLiteral("nam metro")})},
                                  {QStringLiteral("overflow"), 1},
                                  {QStringLiteral("learned"), true},
                                  {QStringLiteral("readOnly"), true},
                                  {QStringLiteral("imported"), true},
                                  {QStringLiteral("spokenLabel"), QStringLiteral("Namma Metro")},
                                  {QStringLiteral("helpText"), QStringLiteral("Opens this team term")}};
            QQuickItem *rowItem = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryRow.qml"),
                                             {{QStringLiteral("row"), row}, {QStringLiteral("selected"), true}},
                                             QSize(640, 74));
            QVERIFY(rowItem);
            QQuickWindow rowWindow;
            rowWindow.resize(640, 74);
            rowWindow.setColor(theme.background());
            rowItem->setParentItem(createThemedHost(engine, rowWindow.contentItem(), 640, 74));
            rowWindow.show();
            QTest::qWait(100);
            QVERIFY(rowWindow.grabWindow().save(QStringLiteral("%1/dictionary/DictionaryRow-%2.png").arg(dir, mode)));
            rowItem->setParentItem(nullptr);
            delete rowItem;

            const QVariantMap item{{QStringLiteral("id"), QStringLiteral("w5")},
                                   {QStringLiteral("term"), QStringLiteral("Canon")},
                                   {QStringLiteral("note"), QStringLiteral("team writing guide")},
                                   {QStringLiteral("forms"), strings({QStringLiteral("cannon"), QStringLiteral("canonical")})},
                                   {QStringLiteral("categories"), strings({QStringLiteral("entities")})},
                                   {QStringLiteral("labelsEditable"), false}};
            QQuickItem *card = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryReadOnlyCard.qml"),
                                          {{QStringLiteral("item"), item}}, QSize(352, 620));
            QVERIFY(card);
            QQuickWindow cardWindow;
            cardWindow.resize(352, 620);
            cardWindow.setColor(theme.background());
            card->setParentItem(createThemedHost(engine, cardWindow.contentItem(), 352, 620));
            cardWindow.show();
            QTest::qWait(100);
            const int fullHeight = qMax(620, qCeil(card->implicitHeight()));
            cardWindow.resize(352, fullHeight);
            card->setHeight(fullHeight);
            QTest::qWait(60);
            QVERIFY(cardWindow.grabWindow().save(QStringLiteral("%1/dictionary/DictionaryReadOnlyCard-%2.png").arg(dir, mode)));
            card->setParentItem(nullptr);
            delete card;
            toolbar->setParentItem(nullptr);
            delete toolbar;
        }
    }
};

QTEST_MAIN(DictionaryFeatureTests)
#include "dictionary_feature_tests.moc"
