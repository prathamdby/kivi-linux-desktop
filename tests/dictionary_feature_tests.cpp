// Dictionary search, categories, sorting, shared badges and the read-only card.

#include "account/dictionary_filter.h"
#include "account/memory_guard.h"
#include "ui/theme.h"

#include <QAccessible>

#include <QDir>
#include <QFile>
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

bool treeHasText(QQuickItem *item, const QString &text) {
    if (!item)
        return false;
    if (item->property("text").toString() == text)
        return true;
    for (QQuickItem *child : item->childItems()) {
        if (treeHasText(child, text))
            return true;
    }
    return false;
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
        QVERIFY(canon->labelsEditable);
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
        QVERIFY(!dictionaryMetadataSnapshot(forest).unavailable);
        items = dictionaryItems(forest);
        for (const DictionaryItem &item : items)
            QVERIFY(item.labelsEditable);
        QJsonObject versionTwo = makeForest().value(QStringLiteral("dictionary_metadata")).toObject();
        versionTwo.insert(QStringLiteral("version"), 2);
        forest.insert(QStringLiteral("dictionary_metadata"), versionTwo);
        QVERIFY(dictionaryMetadataAvailable(forest));
        QVERIFY(!dictionaryMetadataSnapshot(forest).labelsEditable);
        items = dictionaryItems(forest);
        for (const DictionaryItem &item : items) {
            QVERIFY(!item.labelsEditable);
            if (item.id == QLatin1String("w2")) {
                QCOMPARE(item.usage, 9);
                QCOMPARE(item.categories, strings({QStringLiteral("people")}));
            }
        }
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
        QCOMPARE(search->property("placeholderText").toString(), QString());
        QCOMPARE(accessibleText(search, QAccessible::Name), QStringLiteral("Search dictionary"));
        auto *clear = findItem(toolbar, QStringLiteral("dictionarySearchClear"));
        QVERIFY(clear && clear->isVisible());
        QCOMPARE(accessibleText(clear, QAccessible::Name), QStringLiteral("Clear search"));
        auto *clearGlyph = qobject_cast<QQuickItem *>(clear->property("contentItem").value<QObject *>());
        QVERIFY(clearGlyph);
        QVERIFY(clearGlyph->width() >= 8);
        QVERIFY(clearGlyph->height() >= 8);
        const QPointF glyphInSearch = clearGlyph->mapToItem(search, 0, 0);
        QVERIFY(glyphInSearch.x() >= 8);
        QVERIFY(glyphInSearch.y() >= 0);
        QVERIFY(glyphInSearch.x() + clearGlyph->width() <= search->width());
        QVERIFY(glyphInSearch.y() + clearGlyph->height() <= search->height());
        QSignalSpy clearSpy(toolbar, SIGNAL(queryEdited(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          clear->mapToScene(QPointF(clear->width() / 2, clear->height() / 2)).toPoint());
        QCOMPARE(clearSpy.count(), 1);
        QCOMPARE(clearSpy.at(0).at(0).toString(), QString());
        toolbar->setProperty("query", QString());
        QTest::qWait(20);
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Search words"));
        QVERIFY(!clear->isVisible());

        auto *sort = findItem(toolbar, QStringLiteral("dictionarySortPill"));
        QVERIFY(sort);
        QVERIFY(textOf(sort).contains(QStringLiteral("Frequently used")));

        auto *allWords = findItem(toolbar, QStringLiteral("dictionaryAllWords"));
        QVERIFY(allWords);
        QCOMPARE(textOf(allWords), QStringLiteral("All words  0"));
        QCOMPARE(accessibleText(sort, QAccessible::Name), QStringLiteral("Sort words"));
        const QVariantList sortOptions = toolbar->property("sortOptions").toList();
        QCOMPARE(sortOptions.size(), 5);
        QCOMPARE(sortOptions.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("recent"));
        QCOMPARE(sortOptions.at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("alphabetical"));
        QCOMPARE(sortOptions.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("A–Z"));
        QCOMPARE(sortOptions.at(2).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("frequent"));
        QVERIFY(sortOptions.at(2).toMap().value(QStringLiteral("enabled")).toBool());
        toolbar->setProperty("metadataAvailable", false);
        const QVariantList disabledOrders = toolbar->property("sortOptions").toList();
        QVERIFY(disabledOrders.at(1).toMap().value(QStringLiteral("enabled")).toBool());
        QVERIFY(!disabledOrders.at(2).toMap().value(QStringLiteral("enabled")).toBool());
        QVERIFY(!disabledOrders.at(3).toMap().value(QStringLiteral("enabled")).toBool());
        QVERIFY(!disabledOrders.at(4).toMap().value(QStringLiteral("enabled")).toBool());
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

    void rowMarksUseShapes() {
        QFile rowFile(QStringLiteral(":/dictionary/DictionaryRow.qml"));
        QVERIFY(rowFile.open(QIODevice::ReadOnly));
        const QString rowSource = QString::fromUtf8(rowFile.readAll());
        QVERIFY(!rowSource.contains(QStringLiteral("◈")));
        QVERIFY(!rowSource.contains(QStringLiteral("⇩")));
        QVERIFY(!rowSource.contains(QStringLiteral("›")));

        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap row{{QStringLiteral("id"), QStringLiteral("w1")},
                              {QStringLiteral("term"), QStringLiteral("Plover Note")},
                              {QStringLiteral("leadCategory"), QStringLiteral("places")},
                              {QStringLiteral("leadLabel"), QStringLiteral("Places")},
                              {QStringLiteral("learned"), true},
                              {QStringLiteral("readOnly"), true},
                              {QStringLiteral("imported"), true}};
        QQuickItem *rowItem = createItem(engine, QStringLiteral("qrc:/dictionary/DictionaryRow.qml"),
                                         {{QStringLiteral("row"), row}, {QStringLiteral("selected"), false}},
                                         QSize(560, 74));
        QVERIFY(rowItem);
        QQuickWindow window;
        window.resize(560, 74);
        rowItem->setParentItem(createThemedHost(engine, window.contentItem(), 560, 74));
        window.show();
        QTest::qWait(60);

        QVERIFY(!treeHasText(rowItem, QStringLiteral("◈")));
        QVERIFY(!treeHasText(rowItem, QStringLiteral("⇩")));
        QVERIFY(!treeHasText(rowItem, QStringLiteral("›")));

        auto *learned = findItem(rowItem, QStringLiteral("dictionaryLearnedMark"));
        QVERIFY(learned && learned->isVisible());
        QCOMPARE(learned->property("source").toString(), QStringLiteral("qrc:/brand/kivi-bird.png"));

        auto *team = findItem(rowItem, QStringLiteral("dictionaryTeamMark"));
        QVERIFY(team && team->isVisible());
        QCOMPARE(textOf(team), QString());
        QCOMPARE(team->property("pathData").toString(),
                 QStringLiteral("M9,5.6 A3,3 0 1 1 8.99,5.6 Z M3.4,19 C3.4,15.6 5.9,13.6 9,13.6 "
                                "C12.1,13.6 14.6,15.6 14.6,19 Z M15.6,6.1 C16.9,6.4 17.9,7.5 17.9,8.8 "
                                "C17.9,10.1 16.9,11.2 15.6,11.5 M17.2,13.9 C19.2,14.5 20.6,16.2 20.6,18.6"));
        QCOMPARE(team->property("glyphSize").toDouble(), 17.0);
        QCOMPARE(team->property("lead").toDouble(), 5.0);
        QCOMPARE(team->property("stroke").toDouble(), 1.8);
        QCOMPARE(team->width(), 22.0);
        QCOMPARE(accessibleText(team, QAccessible::Name), QStringLiteral("Team term"));
        QCOMPARE(team->property("ink").value<QColor>(),
                 theme.colors().value(QStringLiteral("inkTertiary")).value<QColor>());

        auto *imported = findItem(rowItem, QStringLiteral("dictionaryImportedMark"));
        QVERIFY(imported && imported->isVisible());
        QCOMPARE(textOf(imported), QString());
        QCOMPARE(imported->property("pathData").toString(),
                 QStringLiteral("M4,13 L4,18.3 C4,19.5 5,20.5 6.2,20.5 L17.8,20.5 C19,20.5 20,19.5 "
                                "20,18.3 L20,13 L15.4,13 C15.4,14.9 13.9,16.4 12,16.4 C10.1,16.4 "
                                "8.6,14.9 8.6,13 Z M12,3.5 L12,10.8 M9,7.9 L12,10.9 L15,7.9"));
        QCOMPARE(imported->property("glyphSize").toDouble(), 17.0);
        QCOMPARE(imported->property("lead").toDouble(), 5.0);
        QCOMPARE(imported->property("stroke").toDouble(), 1.8);
        QCOMPARE(accessibleText(imported, QAccessible::Name), QStringLiteral("Imported from Wispr Flow"));
        QCOMPARE(imported->property("ink").value<QColor>(),
                 theme.colors().value(QStringLiteral("inkTertiary")).value<QColor>());

        auto *cue = findItem(rowItem, QStringLiteral("dictionaryRowCue"));
        QVERIFY(cue);
        QCOMPARE(textOf(cue), QString());
        QTest::mouseMove(&window, QPoint(-20, -20));
        QTest::qWait(30);
        QCOMPARE(cue->opacity(), 0.0);
        QTest::mouseMove(&window, QPoint(280, 37));
        QTest::qWait(30);
        QCOMPARE(cue->opacity(), 0.85);
        QTest::mouseMove(&window, QPoint(-20, -20));
        QTest::qWait(30);
        QCOMPARE(cue->opacity(), 0.0);
        QCOMPARE(cue->width(), 26.0);
        QCOMPARE(cue->height(), 14.0);
        QCOMPARE(cue->property("lead").toDouble(), 6.0);
        QCOMPARE(cue->property("tail").toDouble(), 12.0);
        QQuickItem *cueLayout = cue->parentItem();
        QVERIFY(cueLayout);
        QCOMPARE(cue->x() + cue->width() + cue->property("tail").toDouble(), cueLayout->width());
        auto *term = findItem(rowItem, QStringLiteral("dictionaryRowTerm"));
        QVERIFY(term && term->parentItem() && term->parentItem()->parentItem());
        QQuickItem *textColumn = term->parentItem()->parentItem();
        QCOMPARE(cue->x(), textColumn->x() + textColumn->width() + cue->property("lead").toDouble());
        QCOMPARE(cue->property("glyphSize").toDouble(), 14.0);
        QCOMPARE(cue->property("dotRadius").toDouble(), 1.6);
        QVERIFY(!cue->activeFocusOnTab());
        QCOMPARE(cue->property("ink").value<QColor>(),
                 theme.colors().value(QStringLiteral("green")).value<QColor>());

        rowItem->setProperty("selected", true);
        QCOMPARE(cue->opacity(), 0.85);
        rowItem->setProperty("selected", false);
        QCOMPARE(cue->opacity(), 0.0);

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
        auto *description = findItem(card, QStringLiteral("dictionaryDescriptionField"));
        QVERIFY(description);
        QCOMPARE(description->property("placeholderText").toString(), QString());
        QCOMPARE(description->property("text").toString(), QStringLiteral("team writing guide"));
        QVERIFY(description->property("topPadding").toDouble() >= 8);
        auto *noteText = findItem(description, QStringLiteral("dictionaryDescriptionText"));
        QVERIFY(noteText);
        QVERIFY(noteText->y() >= 6);
        QVERIFY(noteText->y() + noteText->height() <= description->height());
        QCOMPARE(textOf(noteText), QStringLiteral("team writing guide"));
        QVERIFY(!treeHasText(card, QStringLiteral("No description")));
        QVERIFY(!treeHasText(card, QStringLiteral("No wrong forms yet.")));
        card->setProperty("item", QVariantMap{});
        QTest::qWait(30);
        QCOMPARE(description->property("placeholderText").toString(), QStringLiteral("e.g. my teammate"));
        auto *preview = findItem(card, QStringLiteral("dictionaryCardPreview"));
        QVERIFY(preview);
        QCOMPARE(accessibleText(preview, QAccessible::Name),
                 QStringLiteral("Kivi writes Aaditya instead of Aditya"));
        termField = findItem(card, QStringLiteral("dictionaryTermField"));
        QCOMPARE(termField->property("placeholderText").toString(), QStringLiteral("e.g. Aaditya"));
        card->setParentItem(nullptr);
        delete card;
    }

    void sourceGaps() {
        const QVector<DictionaryOrderInfo> orders = dictionaryOrders();
        QCOMPARE(orders.at(0).id, QStringLiteral("recent"));
        QCOMPARE(orders.at(1).id, QStringLiteral("alphabetical"));
        QCOMPARE(orders.at(2).id, QStringLiteral("frequent"));
        QCOMPARE(orders.at(3).id, QStringLiteral("taught"));
        QCOMPARE(orders.at(4).id, QStringLiteral("learned"));

        const QVector<DictionaryItem> wide{
            DictionaryItem::fromVariantMap({{QStringLiteral("id"), QStringLiteral("ten")},
                                            {QStringLiteral("term"), QStringLiteral("A10")}}),
            DictionaryItem::fromVariantMap({{QStringLiteral("id"), QStringLiteral("full")},
                                            {QStringLiteral("term"), QStringLiteral("A\uFF12")}}),
            DictionaryItem::fromVariantMap({{QStringLiteral("id"), QStringLiteral("b")},
                                            {QStringLiteral("term"), QStringLiteral("cafe")}}),
            DictionaryItem::fromVariantMap({{QStringLiteral("id"), QStringLiteral("a")},
                                            {QStringLiteral("term"), QStringLiteral("Café")}}),
        };
        DictionaryFilter filter;
        filter.order = QStringLiteral("alphabetical");
        const auto sorted = applyDictionaryFilter(wide, filter);
        QStringList ids;
        for (const DictionaryItem &item : sorted.rows)
            ids.append(item.id);
        QCOMPARE(ids, strings({QStringLiteral("ten"), QStringLiteral("full"), QStringLiteral("a"),
                               QStringLiteral("b")}));

        QJsonObject forest = makeForest();
        const QVector<DictionaryItem> imported = dictionaryItems(forest, strings({QStringLiteral("W4")}));
        bool sawImported = false;
        for (const DictionaryItem &item : imported) {
            if (item.id == QLatin1String("w4")) {
                sawImported = true;
                QVERIFY(item.imported);
            }
        }
        QVERIFY(sawImported);

        QJsonArray trees = forest.value(QStringLiteral("trees")).toArray();
        QJsonObject suppression = trees.at(2).toObject();
        QJsonObject suppressionNode = suppression.value(QStringLiteral("node")).toObject();
        suppressionNode.insert(QStringLiteral("id"), QStringLiteral("sup-1"));
        suppressionNode.insert(QStringLiteral("kind"), QStringLiteral("suppression"));
        suppressionNode.insert(QStringLiteral("canonical_words"), QStringLiteral("Hidden kind"));
        suppression.insert(QStringLiteral("node"), suppressionNode);
        trees.append(suppression);
        QJsonObject unstated = trees.at(3).toObject();
        QJsonObject unstatedNode = unstated.value(QStringLiteral("node")).toObject();
        unstatedNode.insert(QStringLiteral("id"), QStringLiteral("no-state"));
        unstatedNode.remove(QStringLiteral("state"));
        unstatedNode.insert(QStringLiteral("canonical_words"), QStringLiteral("No state"));
        unstatedNode.insert(QStringLiteral("origin"), QStringLiteral("Kivi"));
        unstated.insert(QStringLiteral("node"), unstatedNode);
        trees.append(unstated);
        forest.insert(QStringLiteral("trees"), trees);
        const QVector<DictionaryItem> extra = dictionaryItems(forest);
        bool sawSuppression = false;
        for (const DictionaryItem &item : extra) {
            QVERIFY(item.id != QLatin1String("no-state"));
            if (item.id == QLatin1String("sup-1")) {
                sawSuppression = true;
                QCOMPARE(item.term, QStringLiteral("Hidden kind"));
            }
        }
        QVERIFY(sawSuppression);

        QJsonObject titled = makeForest();
        QJsonArray titledTrees = titled.value(QStringLiteral("trees")).toArray();
        QJsonObject titledTree = titledTrees.at(1).toObject();
        QJsonObject titledNode = titledTree.value(QStringLiteral("node")).toObject();
        titledNode.insert(QStringLiteral("origin"), QStringLiteral("Kivi"));
        titledTree.insert(QStringLiteral("node"), titledNode);
        titledTrees[1] = titledTree;
        titled.insert(QStringLiteral("trees"), titledTrees);
        for (const DictionaryItem &item : dictionaryItems(titled)) {
            if (item.id == QLatin1String("w2")) {
                QVERIFY(!item.learned());
                QVERIFY(!item.taught());
            }
        }

        QJsonObject emptyScope{{QStringLiteral("scope_catalog"), forest.value(QStringLiteral("scope_catalog"))},
                               {QStringLiteral("trees"), QJsonArray{QJsonObject{
                                   {QStringLiteral("node"), QJsonObject{
                                       {QStringLiteral("id"), QStringLiteral("blank-scope")},
                                       {QStringLiteral("canonical_words"), QStringLiteral("Blank")},
                                       {QStringLiteral("description"), QString()},
                                       {QStringLiteral("origin"), QStringLiteral("manual")},
                                       {QStringLiteral("state"), QStringLiteral("active")},
                                       {QStringLiteral("created_at"), QStringLiteral("2026-01-01T00:00:00Z")},
                                       {QStringLiteral("scopes"), QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QString()}}}}}},
                                   {QStringLiteral("aliases"), QJsonArray{}},
                                   {QStringLiteral("children"), QJsonArray{}}}}}};
        QCOMPARE(dictionaryItems(emptyScope).at(0).readOnly, true);
        QVERIFY(memoryTermIsReadOnly(emptyScope, QStringLiteral("blank-scope")));

        QJsonObject metadata = makeForest().value(QStringLiteral("dictionary_metadata")).toObject();
        QJsonArray terms = metadata.value(QStringLiteral("terms")).toArray();
        terms.append(QJsonObject{{QStringLiteral("object_id"), QStringLiteral("w2")},
                                 {QStringLiteral("categories"), QJsonArray{QStringLiteral("places")}},
                                 {QStringLiteral("usage_count"), 99}});
        terms.append(QJsonObject{{QStringLiteral("object_id"), QStringLiteral("bad-cat")},
                                 {QStringLiteral("categories"), QJsonArray{QStringLiteral("people"), 1}},
                                 {QStringLiteral("usage_count"), 4}});
        terms.append(QJsonObject{{QStringLiteral("object_id"), QStringLiteral("unknown-cat")},
                                 {QStringLiteral("categories"), QJsonArray{QStringLiteral("people"), QString()}},
                                 {QStringLiteral("usage_count"), -3}});
        metadata.insert(QStringLiteral("terms"), terms);
        metadata.remove(QStringLiteral("version"));
        QJsonObject parsedForest = makeForest();
        parsedForest.insert(QStringLiteral("dictionary_metadata"), metadata);
        QJsonArray parsedTrees = parsedForest.value(QStringLiteral("trees")).toArray();
        QJsonObject unknownTree = parsedTrees.at(0).toObject();
        QJsonObject unknownNode = unknownTree.value(QStringLiteral("node")).toObject();
        unknownNode.insert(QStringLiteral("id"), QStringLiteral("unknown-cat"));
        unknownTree.insert(QStringLiteral("node"), unknownNode);
        parsedTrees.append(unknownTree);
        QJsonObject badTree = parsedTrees.at(0).toObject();
        QJsonObject badNode = badTree.value(QStringLiteral("node")).toObject();
        badNode.insert(QStringLiteral("id"), QStringLiteral("bad-cat"));
        badTree.insert(QStringLiteral("node"), badNode);
        parsedTrees.append(badTree);
        parsedForest.insert(QStringLiteral("trees"), parsedTrees);
        QVERIFY(dictionaryMetadataSnapshot(parsedForest).labelsEditable);
        for (const DictionaryItem &item : dictionaryItems(parsedForest)) {
            if (item.id == QLatin1String("w2")) {
                QCOMPARE(item.usage, 9);
                QCOMPARE(item.categories, strings({QStringLiteral("people")}));
            }
            if (item.id == QLatin1String("bad-cat")) {
                QVERIFY(item.labelsEditable);
                QCOMPARE(item.categories, strings({QStringLiteral("other")}));
                QCOMPARE(item.usage, 4);
            }
            if (item.id == QLatin1String("unknown-cat")) {
                QVERIFY(!item.labelsEditable);
                QCOMPARE(item.usage, 0);
            }
        }

        const DictionaryMetadataSnapshot kept = dictionaryMetadataSnapshot(makeForest());
        QJsonObject dropped = makeForest();
        dropped.insert(QStringLiteral("dictionary_metadata"), QJsonValue::Null);
        QVERIFY(dictionaryMetadataSnapshot(dropped).unavailable);
        QVERIFY(!dictionaryMetadataSnapshot(dropped).available);
        const DictionaryMetadataSnapshot remembered = dictionaryMetadataResolved(dropped, kept);
        QVERIFY(remembered.available);
        QCOMPARE(remembered.terms.value(QStringLiteral("w2")).usage, 9);
        const QVector<DictionaryItem> rememberedItems = dictionaryItems(dropped, remembered, {});
        bool rememberedUsage = false;
        for (const DictionaryItem &item : rememberedItems) {
            if (item.id == QLatin1String("w2")) {
                rememberedUsage = true;
                QCOMPARE(item.usage, 9);
            }
        }
        QVERIFY(rememberedUsage);
        QJsonObject absent = makeForest();
        absent.remove(QStringLiteral("dictionary_metadata"));
        QVERIFY(!dictionaryMetadataResolved(absent, kept).available);

        DictionaryViewMemory memory;
        memory.order = QStringLiteral("frequent");
        memory.query = QStringLiteral("nama");
        memory.categories = strings({QStringLiteral("places")});
        memory.categoriesOpen = true;
        memory.noteMetadata(false);
        QCOMPARE(memory.order, QStringLiteral("recent"));
        QCOMPARE(memory.held, QStringLiteral("frequent"));
        memory.noteMetadata(true);
        QCOMPARE(memory.order, QStringLiteral("frequent"));
        QVERIFY(memory.held.isEmpty());
        memory.noteMetadata(false);
        memory.chooseOrder(QStringLiteral("alphabetical"));
        QVERIFY(memory.held.isEmpty());
        memory.noteMetadata(true);
        QCOMPARE(memory.order, QStringLiteral("alphabetical"));
        memory.resetAccount();
        QCOMPARE(memory.query, QString());
        QVERIFY(memory.categories.isEmpty());
        QVERIFY(!memory.categoriesOpen);
        QCOMPARE(memory.order, QStringLiteral("recent"));
        QVERIFY(memory.held.isEmpty());

        QJsonObject guarded = makeForest();
        QJsonArray guardedTrees = guarded.value(QStringLiteral("trees")).toArray();
        QJsonObject teamTree = guardedTrees.at(4).toObject();
        teamTree.insert(QStringLiteral("aliases"), QJsonArray{QJsonObject{
            {QStringLiteral("id"), QStringLiteral("team-alias")},
            {QStringLiteral("heard_form"), QStringLiteral("cannon")},
            {QStringLiteral("alias_source"), QStringLiteral("user")}}});
        guardedTrees[4] = teamTree;
        QJsonObject personalTree = guardedTrees.at(0).toObject();
        QJsonArray personalAliases = personalTree.value(QStringLiteral("aliases")).toArray();
        personalAliases.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("personal-alias")},
                                           {QStringLiteral("heard_form"), QStringLiteral("extra")},
                                           {QStringLiteral("alias_source"), QStringLiteral("user")}});
        personalTree.insert(QStringLiteral("aliases"), personalAliases);
        guardedTrees[0] = personalTree;
        guarded.insert(QStringLiteral("trees"), guardedTrees);
        guarded.insert(QStringLiteral("tombstones"), QJsonArray{
            QJsonObject{{QStringLiteral("id"), QStringLiteral("tomb-team")},
                        {QStringLiteral("scopes"), QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-team")}}}}},
            QJsonObject{{QStringLiteral("id"), QStringLiteral("tomb-personal")},
                        {QStringLiteral("scopes"), QJsonArray{QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("scope-everywhere")}}}}},
        });
        const MemoryGuardResult aliasTeam = checkMemoryMutation(guarded, QStringLiteral("team-alias"), QStringLiteral("alias"));
        QVERIFY(!aliasTeam.allowed);
        QCOMPARE(aliasTeam.error, QStringLiteral("Your team shares this term. You can’t change it here."));
        const MemoryGuardResult aliasPersonal = checkMemoryMutation(guarded, QStringLiteral("personal-alias"), QStringLiteral("alias"));
        QVERIFY(aliasPersonal.allowed);
        const MemoryGuardResult restoreTeam = checkMemoryMutation(guarded, QStringLiteral("tomb-team"), QStringLiteral("restore"));
        QVERIFY(!restoreTeam.allowed);
        const MemoryGuardResult restorePersonal = checkMemoryMutation(guarded, QStringLiteral("tomb-personal"), QStringLiteral("restore"));
        QVERIFY(restorePersonal.allowed);
        const MemoryGuardResult restoreMissing = checkMemoryMutation(guarded, QStringLiteral("tomb-missing"), QStringLiteral("restore"));
        QVERIFY(!restoreMissing.allowed);
        QCOMPARE(restoreMissing.error, QStringLiteral("The term no longer exists."));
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
                                              {QStringLiteral("categoriesOpen"), true},
                                              {QStringLiteral("allCount"), 6}},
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
            QQuickItem *cardHost = createThemedHost(engine, cardWindow.contentItem(), 352, 620);
            card->setParentItem(cardHost);
            cardWindow.show();
            QTest::qWait(100);
            const int fullHeight = qMax(620, qCeil(card->implicitHeight()));
            cardWindow.resize(352, fullHeight);
            cardHost->setHeight(fullHeight);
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
