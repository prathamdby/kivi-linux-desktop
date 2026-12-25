// Record page "Your space" card states, copy, and layout.

#include "core/record_space_view.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>

#include <QAccessible>
#include <QFontDatabase>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlListReference>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVector3D>
#include <QtMath>
#include <QtTest>

using namespace Kivi;

namespace {

QDateTime at(const char *iso) {
    return QDateTime::fromString(QString::fromLatin1(iso), Qt::ISODate).toUTC();
}

RecordSpaceWordFact word(const QString &text, const QString &heard, bool learned, const char *iso) {
    RecordSpaceWordFact fact;
    fact.id = text;
    fact.text = text;
    fact.heard = heard;
    fact.learned = learned;
    if (iso) {
        fact.createdAt = at(iso);
        fact.dated = true;
    }
    return fact;
}

RecordSpaceStyleFact style(const QString &name, const QString &slot, int takes, const QStringList &apps) {
    RecordSpaceStyleFact fact;
    fact.style = name;
    fact.slotName = slot;
    fact.takes = takes;
    fact.apps = apps;
    return fact;
}

QVariantMap viewOf(const RecordSpaceFacts &facts) {
    return recordSpaceView(facts);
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
    for (auto it = props.cbegin(); it != props.cend(); ++it)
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
    if (!host)
        return nullptr;
    host->setParent(parent);
    host->setParentItem(parent);
    host->setSize(QSizeF(width, height));
    return host;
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

QString accessibleText(QQuickItem *item, QAccessible::Text kind) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(kind) : QString();
}

QStringList textsNamed(QQuickItem *root, const QString &prefix) {
    QStringList found;
    if (!root)
        return found;
    if (root->objectName().startsWith(prefix) && root->property("text").isValid())
        found << root->property("text").toString();
    for (QQuickItem *child : root->childItems())
        found += textsNamed(child, prefix);
    return found;
}

QObject *barGrowScale(QQuickItem *bar) {
    if (!bar)
        return nullptr;
    if (QObject *named = bar->findChild<QObject *>(QStringLiteral("recordSpaceStylesBarScale")))
        return named;
    QQmlListReference transforms(bar, "transform");
    if (!transforms.isValid())
        return nullptr;
    for (int i = 0; i < transforms.count(); ++i) {
        QObject *entry = transforms.at(i);
        if (entry && entry->objectName() == QLatin1String("recordSpaceStylesBarScale"))
            return entry;
    }
    return nullptr;
}

bool near(qreal actual, qreal expected) {
    return std::abs(actual - expected) <= 0.5;
}

qreal gapBetween(QQuickItem *above, QQuickItem *below, QQuickItem *space) {
    const qreal aboveBottom = above->mapToItem(space, QPointF(0, above->height())).y();
    const qreal belowTop = below->mapToItem(space, QPointF(0, 0)).y();
    return belowTop - aboveBottom;
}

} // namespace

class RecordSpaceUiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
        QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/spacegrotesk-semibold.ttf"));
        QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/spacegrotesk-medium.ttf"));
    }

    void numberUsesIndianGrouping() {
        QCOMPARE(recordSpaceNumber(0), QStringLiteral("0"));
        QCOMPARE(recordSpaceNumber(1), QStringLiteral("1"));
        QCOMPARE(recordSpaceNumber(999), QStringLiteral("999"));
        QCOMPARE(recordSpaceNumber(1000), QStringLiteral("1,000"));
        QCOMPARE(recordSpaceNumber(10000), QStringLiteral("10,000"));
        QCOMPARE(recordSpaceNumber(100000), QStringLiteral("1,00,000"));
        QCOMPARE(recordSpaceNumber(1234567), QStringLiteral("12,34,567"));
        QCOMPARE(recordSpacePlural(1, QStringLiteral("voice edit"), QStringLiteral("voice edits")),
                 QStringLiteral("1 voice edit"));
        QCOMPARE(recordSpacePlural(0, QStringLiteral("voice edit"), QStringLiteral("voice edits")),
                 QStringLiteral("0 voice edits"));
        QCOMPARE(recordSpacePlural(2, QStringLiteral("Hey Kivi ask"), QStringLiteral("Hey Kivi asks")),
                 QStringLiteral("2 Hey Kivi asks"));
    }

    void voiceSelectsUsedAndNeverUsed() {
        RecordSpaceFacts never;
        never.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("K")};
        const QVariantMap ask = viewOf(never).value(QStringLiteral("voice")).toMap();
        QCOMPARE(ask.value(QStringLiteral("name")).toString(), QStringLiteral("Voice edit and Hey Kivi"));
        QCOMPARE(ask.value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Voice edit and Hey Kivi. Ask Kivi"));
        QVERIFY(!ask.value(QStringLiteral("used")).toBool());
        QCOMPARE(ask.value(QStringLiteral("headline")).toString(), QStringLiteral("Ask Kivi"));
        QCOMPARE(ask.value(QStringLiteral("sub")).toString(),
                 QStringLiteral("Select text, press Ctrl + Alt + K and ask for changes"));
        QCOMPARE(ask.value(QStringLiteral("bubbles")).toStringList(),
                 QStringList({QStringLiteral("Make this a short reply in Hindi"),
                              QStringLiteral("Turn this into bullets")}));
        QCOMPARE(ask.value(QStringLiteral("foot")).toString(), QStringLiteral("How it works"));
        QCOMPARE(ask.value(QStringLiteral("howToTab")).toString(), QStringLiteral("edit"));

        RecordSpaceFacts noKey;
        const QVariantMap locked = viewOf(noKey).value(QStringLiteral("voice")).toMap();
        QCOMPARE(locked.value(QStringLiteral("sub")).toString(),
                 QStringLiteral("Turn on the Hey Kivi key in Settings first."));

        RecordSpaceFacts used;
        used.usedEdit = true;
        used.editsToday = 1;
        used.asksToday = 2;
        used.heyKiviKeys = {QStringLiteral("Ctrl")};
        const QVariantMap counts = viewOf(used).value(QStringLiteral("voice")).toMap();
        QVERIFY(counts.value(QStringLiteral("used")).toBool());
        QCOMPARE(counts.value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Voice edit and Hey Kivi. 1 voice edit and 2 Hey Kivi asks today"));
        QVERIFY(counts.value(QStringLiteral("headline")).toString().isEmpty());
        QCOMPARE(counts.value(QStringLiteral("askLabel")).toString(), QStringLiteral("Ask Kivi"));
        const QVariantMap edits = counts.value(QStringLiteral("edits")).toMap();
        QCOMPARE(edits.value(QStringLiteral("caption")).toString(), QStringLiteral("voice edit"));
        QCOMPARE(edits.value(QStringLiteral("tip")).toString(), QStringLiteral("Voice edits today"));
        QCOMPARE(edits.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("1 voice edit"));
        const QVariantMap asks = counts.value(QStringLiteral("asks")).toMap();
        QCOMPARE(asks.value(QStringLiteral("caption")).toString(), QStringLiteral("Hey Kivi asks"));
        QCOMPARE(asks.value(QStringLiteral("tip")).toString(), QStringLiteral("Hey Kivi asks today"));
        QCOMPARE(counts.value(QStringLiteral("howToTab")).toString(), QStringLiteral("hey"));

        RecordSpaceFacts hey;
        hey.usedHey = true;
        hey.usedEdit = true;
        QCOMPARE(viewOf(hey).value(QStringLiteral("voice")).toMap().value(QStringLiteral("howToTab")).toString(),
                 QStringLiteral("edit"));

        RecordSpaceFacts first;
        first.firstDay = true;
        first.usedEdit = true;
        first.editsToday = 4;
        const QVariantMap firstCard = viewOf(first).value(QStringLiteral("voice")).toMap();
        QVERIFY(!firstCard.value(QStringLiteral("used")).toBool());
        QCOMPARE(firstCard.value(QStringLiteral("headline")).toString(), QStringLiteral("Ask Kivi"));
    }

    void dictionarySelectsEmptySeededNewAndRecent() {
        const QDateTime now = at("2026-12-25T12:00:00Z");
        RecordSpaceFacts empty;
        empty.now = now;
        const QVariantMap blank = viewOf(empty).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(blank.value(QStringLiteral("mode")).toString(), QStringLiteral("empty"));
        QCOMPARE(blank.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. Your words"));
        QCOMPARE(blank.value(QStringLiteral("headline")).toString(), QStringLiteral("Your words"));
        QCOMPARE(blank.value(QStringLiteral("sub")).toString(),
                 QStringLiteral("Kivi spells names and phrases your way"));
        QCOMPARE(blank.value(QStringLiteral("foot")).toString(), QStringLiteral("Add word"));
        QCOMPARE(blank.value(QStringLiteral("footIcon")).toString(), QStringLiteral("plus"));
        const QVariantList examples = blank.value(QStringLiteral("fixes")).toList();
        QCOMPARE(examples.size(), 2);
        QCOMPARE(examples.at(0).toMap().value(QStringLiteral("heard")).toString(), QStringLiteral("nama metro"));
        QCOMPARE(examples.at(0).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Namma Metro"));
        QCOMPARE(examples.at(0).toMap().value(QStringLiteral("spacing")).toInt(), 8);
        QVERIFY(examples.at(0).toMap().value(QStringLiteral("tip")).toString().isEmpty());
        QCOMPARE(examples.at(1).toMap().value(QStringLiteral("heard")).toString(), QStringLiteral("Riya"));
        QCOMPARE(examples.at(1).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Rhea"));

        RecordSpaceFacts seeded;
        seeded.now = now;
        seeded.words = {word(QStringLiteral("Namma Metro"), QStringLiteral("nama metro"), false, "2026-12-01T00:00:00Z"),
                        word(QStringLiteral("Rhea"), QStringLiteral("Riya, Ria"), false, "2026-12-02T00:00:00Z")};
        const QVariantMap names = viewOf(seeded).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(names.value(QStringLiteral("mode")).toString(), QStringLiteral("seeded"));
        QCOMPARE(names.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. 2 words"));
        QCOMPARE(names.value(QStringLiteral("headline")).toString(), QStringLiteral("Your words"));
        QCOMPARE(names.value(QStringLiteral("sub")).toString(), QStringLiteral("Names Kivi spells your way"));
        QCOMPARE(names.value(QStringLiteral("chips")).toStringList(),
                 QStringList({QStringLiteral("Rhea"), QStringLiteral("Namma Metro")}));
        QCOMPARE(names.value(QStringLiteral("foot")).toString(), QStringLiteral("Add word"));

        RecordSpaceFacts seededFirst;
        seededFirst.now = now;
        seededFirst.firstDay = true;
        seededFirst.words = seeded.words;
        const QVariantMap seededDay = viewOf(seededFirst).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(seededDay.value(QStringLiteral("mode")).toString(), QStringLiteral("seeded"));
        QCOMPARE(seededDay.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. Your words"));

        RecordSpaceFacts fresh;
        fresh.now = now;
        fresh.words = {word(QStringLiteral("Older"), QStringLiteral("old form"), true, "2026-12-20T12:00:00Z"),
                       word(QStringLiteral("Newest"), QStringLiteral("new form, other"), true, "2026-12-24T08:00:00Z"),
                       word(QStringLiteral("Edge"), QStringLiteral("edge"), true, "2026-12-18T12:00:00Z"),
                       word(QStringLiteral("Outside"), QStringLiteral("out"), true, "2026-12-18T11:59:59Z"),
                       word(QStringLiteral("Future"), QStringLiteral("later"), true, "2026-12-25T12:00:01Z"),
                       word(QStringLiteral("Undated"), QStringLiteral("none"), true, nullptr),
                       word(QStringLiteral("Taught"), QStringLiteral("taught"), false, "2026-12-24T09:00:00Z")};
        const QVariantMap learned = viewOf(fresh).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(learned.value(QStringLiteral("mode")).toString(), QStringLiteral("new"));
        QCOMPARE(learned.value(QStringLiteral("newCount")).toInt(), 3);
        QCOMPARE(learned.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. 3 new words"));
        QCOMPARE(learned.value(QStringLiteral("headline")).toString(), QStringLiteral("3"));
        QCOMPARE(learned.value(QStringLiteral("unit")).toString(), QStringLiteral("new words"));
        QCOMPARE(learned.value(QStringLiteral("sub")).toString(), QStringLiteral("Learned from your takes"));
        QCOMPARE(learned.value(QStringLiteral("foot")).toString(), QStringLiteral("Review"));
        const QVariantList fixes = learned.value(QStringLiteral("fixes")).toList();
        QCOMPARE(fixes.size(), 3);
        QCOMPARE(fixes.at(0).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Newest"));
        QCOMPARE(fixes.at(0).toMap().value(QStringLiteral("heard")).toString(), QStringLiteral("new form"));
        QCOMPARE(fixes.at(1).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Older"));
        QCOMPARE(fixes.at(2).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Edge"));
        QCOMPARE(fixes.at(0).toMap().value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Kivi heard new form and writes Newest"));
        QVERIFY(!fixes.at(0).toMap().value(QStringLiteral("accessibleName")).toString().contains(
            QStringLiteral("now")));
        QCOMPARE(fixes.at(0).toMap().value(QStringLiteral("tip")).toString(),
                 QStringLiteral("Kivi heard \u201cnew form\u201d and now writes Newest"));
        QVERIFY(fixes.at(0).toMap().value(QStringLiteral("tip")).toString().contains(QChar(0x201C)));
        QVERIFY(fixes.at(0).toMap().value(QStringLiteral("tip")).toString().contains(QChar(0x201D)));

        RecordSpaceFacts oneNew;
        oneNew.now = now;
        oneNew.words = {word(QStringLiteral("Rhea"), QStringLiteral("Riya"), true, "2026-12-24T08:00:00Z")};
        const QVariantMap single = viewOf(oneNew).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(single.value(QStringLiteral("mode")).toString(), QStringLiteral("new"));
        QCOMPARE(single.value(QStringLiteral("unit")).toString(), QStringLiteral("new word"));
        QCOMPARE(single.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. 1 new word"));

        RecordSpaceFacts recentFacts;
        recentFacts.now = now;
        recentFacts.words = {word(QStringLiteral("One"), QStringLiteral("1"), false, "2026-11-01T00:00:00Z"),
                             word(QStringLiteral("Two"), {}, false, "2026-11-02T00:00:00Z"),
                             word(QStringLiteral("Three"), QStringLiteral("3"), false, "2026-11-04T00:00:00Z"),
                             word(QStringLiteral("Four"), QStringLiteral("4"), false, "2026-11-03T00:00:00Z")};
        const QVariantMap recent = viewOf(recentFacts).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(recent.value(QStringLiteral("mode")).toString(), QStringLiteral("recent"));
        QCOMPARE(recent.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Dictionary. 4 words"));
        QCOMPARE(recent.value(QStringLiteral("headline")).toString(), QStringLiteral("4"));
        QCOMPARE(recent.value(QStringLiteral("unit")).toString(), QStringLiteral("words"));
        QCOMPARE(recent.value(QStringLiteral("sub")).toString(), QStringLiteral("Recently added"));
        QVERIFY(recent.value(QStringLiteral("foot")).toString().isEmpty());
        const QVariantList recentFixes = recent.value(QStringLiteral("fixes")).toList();
        QCOMPARE(recentFixes.size(), 3);
        QCOMPARE(recentFixes.at(0).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Three"));
        QCOMPARE(recentFixes.at(1).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Four"));
        QCOMPARE(recentFixes.at(1).toMap().value(QStringLiteral("heard")).toString(), QStringLiteral("4"));
        QCOMPARE(recentFixes.at(2).toMap().value(QStringLiteral("right")).toString(), QStringLiteral("Two"));
        QCOMPARE(recentFixes.at(2).toMap().value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Two"));
        QCOMPARE(recentFixes.at(2).toMap().value(QStringLiteral("tip")).toString(),
                 QStringLiteral("Kivi learned Two from your takes"));

        RecordSpaceFacts firstWithNew;
        firstWithNew.now = now;
        firstWithNew.firstDay = true;
        firstWithNew.words = fresh.words;
        const QVariantMap hidden = viewOf(firstWithNew).value(QStringLiteral("dictionary")).toMap();
        QCOMPARE(hidden.value(QStringLiteral("mode")).toString(), QStringLiteral("empty"));
        QCOMPARE(hidden.value(QStringLiteral("fixes")).toList().at(0).toMap().value(QStringLiteral("right")).toString(),
                 QStringLiteral("Namma Metro"));

        RecordSpaceFacts unloaded;
        unloaded.dictionaryLoaded = false;
        unloaded.now = now;
        unloaded.words = seeded.words;
        QCOMPARE(viewOf(unloaded).value(QStringLiteral("dictionary")).toMap().value(QStringLiteral("mode")).toString(),
                 QStringLiteral("empty"));
    }

    void stylesOrderSlotsAndLargestRemainder() {
        QCOMPARE(recordSpaceSlotOrder(),
                 QStringList({QStringLiteral("Work Messaging"), QStringLiteral("Email"),
                              QStringLiteral("Personal Messaging"), QStringLiteral("Other Apps"),
                              QStringLiteral("Developer")}));
        QCOMPARE(recordSpaceSlotIndex(QStringLiteral("Developer")), 4);
        QCOMPARE(recordSpaceSlotIndex(QStringLiteral("Missing"), 3), 8);
        QCOMPARE(recordSpacePercents({}), QVector<int>());
        QCOMPARE(recordSpacePercents({1, 1, 1}), QVector<int>({34, 33, 33}));
        QCOMPARE(recordSpacePercents({2, 1}), QVector<int>({67, 33}));
        QCOMPARE(recordSpacePercents({1, 1, 1, 1, 1, 1}), QVector<int>({17, 17, 17, 17, 16, 16}));
        int sum = 0;
        for (int share : recordSpacePercents({1, 1, 1, 1, 1, 1}))
            sum += share;
        QCOMPARE(sum, 100);
        QCOMPARE(recordSpaceStyleColor(0, true), QStringLiteral("#30BCED"));
        QCOMPARE(recordSpaceStyleColor(1, false), QStringLiteral("#FCE57A"));
        QCOMPARE(recordSpaceStyleColor(2, true), QStringLiteral("#FF7A59"));
        QCOMPARE(recordSpaceStyleColor(4, true), QStringLiteral("#B9A2F2"));
        QCOMPARE(recordSpaceStyleColor(4, false), QStringLiteral("#5B3E9E"));
        QCOMPARE(recordSpaceStyleColor(3, true), QStringLiteral("#6FD0C6"));
        QCOMPARE(recordSpaceStyleColor(3, false), QStringLiteral("#1F6F6A"));
        QCOMPARE(recordSpaceAppLabel(QStringLiteral("slack.exe"), {}), QStringLiteral("Slack"));
        QCOMPARE(recordSpaceAppLabel(QStringLiteral("com.foo.Bar"), {}), QStringLiteral("Bar"));

        RecordSpaceFacts today;
        today.stylesLoaded = true;
        today.spokeToday = true;
        today.night = true;
        today.styles = {style(QStringLiteral("Developer"), QStringLiteral("Developer"), 1, {QStringLiteral("code.exe")}),
                        style(QStringLiteral("Email"), QStringLiteral("Email"), 1, {QStringLiteral("olk.exe")}),
                        style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 1,
                              {QStringLiteral("slack.exe")})};
        today.appLabels.insert(QStringLiteral("slack.exe"), QStringLiteral("Slack"));
        const QVariantMap used = viewOf(today).value(QStringLiteral("styles")).toMap();
        QVERIFY(used.value(QStringLiteral("today")).toBool());
        QCOMPARE(used.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Styles. 3 styles today"));
        QCOMPARE(used.value(QStringLiteral("headline")).toString(), QStringLiteral("3"));
        QCOMPARE(used.value(QStringLiteral("unit")).toString(), QStringLiteral("styles today"));
        QCOMPARE(used.value(QStringLiteral("sub")).toString(), QStringLiteral("Kivi matched each app\u2019s tone"));
        QVERIFY(used.value(QStringLiteral("foot")).toString().isEmpty());
        QVERIFY(used.value(QStringLiteral("examples")).toList().isEmpty());
        const QVariantList legend = used.value(QStringLiteral("legend")).toList();
        QCOMPARE(legend.size(), 3);
        QCOMPARE(legend.at(0).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Work Messaging"));
        QCOMPARE(legend.at(0).toMap().value(QStringLiteral("percent")).toInt(), 34);
        QCOMPARE(legend.at(0).toMap().value(QStringLiteral("percentLabel")).toString(), QStringLiteral("34%"));
        QCOMPARE(legend.at(0).toMap().value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Work Messaging, 34%"));
        QCOMPARE(legend.at(0).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#30BCED"));
        QCOMPARE(legend.at(1).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Email"));
        QCOMPARE(legend.at(1).toMap().value(QStringLiteral("percent")).toInt(), 33);
        QCOMPARE(legend.at(2).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Developer"));
        QCOMPARE(legend.at(2).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#B9A2F2"));
        QCOMPARE(used.value(QStringLiteral("bar")).toMap().value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Work Messaging 34%, Email 33%, Developer 33%"));
        QCOMPARE(used.value(QStringLiteral("bar")).toMap().value(QStringLiteral("segments")).toList().at(0).toMap().value(
                     QStringLiteral("tooltip")).toString(),
                 QStringLiteral("Work Messaging: 1 take"));

        RecordSpaceFacts one;
        one.stylesLoaded = true;
        one.spokeToday = true;
        one.styles = {style(QStringLiteral("Email"), QStringLiteral("Email"), 2, {QStringLiteral("olk.exe")})};
        const QVariantMap single = viewOf(one).value(QStringLiteral("styles")).toMap();
        QCOMPARE(single.value(QStringLiteral("unit")).toString(), QStringLiteral("style today"));
        QCOMPARE(single.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Styles. 1 style today"));

        RecordSpaceFacts dup;
        dup.stylesLoaded = true;
        dup.spokeToday = true;
        RecordSpaceStyleFact firstEmail = style(QStringLiteral("Email"), QStringLiteral("Email"), 2, {QStringLiteral("a.exe")});
        RecordSpaceStyleFact work = style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 1,
                                           {QStringLiteral("b.exe")});
        RecordSpaceStyleFact secondEmail = style(QStringLiteral("Email"), QStringLiteral("Email"), 1, {QStringLiteral("c.exe")});
        dup.styles = {firstEmail, work, secondEmail};
        const QVariantList dupLegend = viewOf(dup).value(QStringLiteral("styles")).toMap().value(QStringLiteral("legend")).toList();
        QCOMPARE(dupLegend.at(0).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Email"));
        QCOMPARE(dupLegend.at(0).toMap().value(QStringLiteral("percent")).toInt(), 50);
        QCOMPARE(dupLegend.at(2).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Email"));
        QCOMPARE(dupLegend.at(2).toMap().value(QStringLiteral("percent")).toInt(), 50);

        RecordSpaceFacts parked;
        parked.stylesLoaded = true;
        parked.spokeToday = false;
        parked.night = false;
        parked.styles = {style(QStringLiteral("Developer"), QStringLiteral("Developer"), 0, {QStringLiteral("code.exe")}),
                         style(QStringLiteral("Beta"), QStringLiteral("Other Apps"), 0, {}),
                         style(QStringLiteral("Alpha"), QStringLiteral("Other Apps"), 0, {QStringLiteral("notes.exe")}),
                         style(QStringLiteral("Email"), QStringLiteral("Email"), 0, {QStringLiteral("olk.exe")})};
        parked.appLabels.insert(QStringLiteral("olk.exe"), QStringLiteral("Outlook"));
        const QVariantMap quiet = viewOf(parked).value(QStringLiteral("styles")).toMap();
        QVERIFY(!quiet.value(QStringLiteral("today")).toBool());
        QCOMPARE(quiet.value(QStringLiteral("accessibleName")).toString(), QStringLiteral("Styles. Sound like you"));
        QCOMPARE(quiet.value(QStringLiteral("headline")).toString(), QStringLiteral("Sound like you"));
        QCOMPARE(quiet.value(QStringLiteral("sub")).toString(), QStringLiteral("Email in Outlook, alpha in Notes"));
        QCOMPARE(quiet.value(QStringLiteral("foot")).toString(), QStringLiteral("Choose styles"));
        QVERIFY(quiet.value(QStringLiteral("examples")).toList().isEmpty());
        const QVariantList quietLegend = quiet.value(QStringLiteral("legend")).toList();
        QCOMPARE(quietLegend.size(), 3);
        QCOMPARE(quietLegend.at(0).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Email"));
        QCOMPARE(quietLegend.at(1).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Alpha"));
        QCOMPARE(quietLegend.at(2).toMap().value(QStringLiteral("style")).toString(), QStringLiteral("Beta"));
        QVERIFY(!quietLegend.at(0).toMap().contains(QStringLiteral("percent"))
                || quietLegend.at(0).toMap().value(QStringLiteral("percentLabel")).toString().isEmpty());
        QCOMPARE(quietLegend.at(0).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#FCE57A"));
        QCOMPARE(quietLegend.at(1).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#1F6F6A"));

        RecordSpaceFacts skippedApp;
        skippedApp.stylesLoaded = true;
        RecordSpaceStyleFact bare = style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 0, {});
        RecordSpaceStyleFact mail = style(QStringLiteral("Email"), QStringLiteral("Email"), 0, {QStringLiteral("olk.exe")});
        skippedApp.styles = {bare, mail};
        skippedApp.appLabels.insert(QStringLiteral("olk.exe"), QStringLiteral("Outlook"));
        QCOMPARE(viewOf(skippedApp).value(QStringLiteral("styles")).toMap().value(QStringLiteral("sub")).toString(),
                 QStringLiteral("email in Outlook"));

        RecordSpaceFacts none;
        const QVariantMap missing = viewOf(none).value(QStringLiteral("styles")).toMap();
        QVERIFY(!missing.value(QStringLiteral("today")).toBool());
        QCOMPARE(missing.value(QStringLiteral("sub")).toString(),
                 QStringLiteral("Same words, the right tone for each app"));
        QCOMPARE(missing.value(QStringLiteral("foot")).toString(), QStringLiteral("Choose styles"));
        const QVariantList samples = missing.value(QStringLiteral("examples")).toList();
        QCOMPARE(samples.size(), 2);
        QCOMPARE(samples.at(0).toMap().value(QStringLiteral("app")).toString(), QStringLiteral("slack.exe"));
        QCOMPARE(samples.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Slack"));
        QCOMPARE(samples.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("running 5 min late"));
        QCOMPARE(samples.at(0).toMap().value(QStringLiteral("accessibleName")).toString(),
                 QStringLiteral("Slack: running 5 min late"));
        QCOMPARE(samples.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Outlook"));
        QCOMPARE(samples.at(1).toMap().value(QStringLiteral("text")).toString(),
                 QStringLiteral("Hi Ravi, running five minutes late."));

        RecordSpaceFacts ignored;
        ignored.stylesLoaded = false;
        ignored.spokeToday = true;
        ignored.styles = today.styles;
        QVERIFY(viewOf(ignored).value(QStringLiteral("styles")).toMap().value(QStringLiteral("examples")).toList().size()
                == 2);
    }

    void fixRowStrikesHeardInDanger() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceFixRow.qml"),
                                     {{QStringLiteral("heard"), QStringLiteral("nama metro")},
                                      {QStringLiteral("written"), QStringLiteral("Namma Metro")},
                                      {QStringLiteral("spacing"), 8}},
                                     QSize(280, 24));
        QVERIFY(row);
        QQuickWindow window;
        window.resize(280, 24);
        window.setColor(theme.background());
        row->setParentItem(createThemedHost(engine, window.contentItem(), 280, 24));
        window.show();
        QTest::qWait(30);
        QCOMPARE(accessibleText(row, QAccessible::Name),
                 QStringLiteral("Kivi heard nama metro and writes Namma Metro"));
        QVERIFY(!accessibleText(row, QAccessible::Name).contains(QStringLiteral("now")));
        row->setProperty("tip", QStringLiteral("Kivi heard \u201cnama metro\u201d and now writes Namma Metro"));
        QCOMPARE(row->property("tip").toString(),
                 QStringLiteral("Kivi heard \u201cnama metro\u201d and now writes Namma Metro"));
        auto *strike = findItem(row, QStringLiteral("recordSpaceFixStrike"));
        QVERIFY(strike);
        QVERIFY(strike->isVisible());
        QCOMPARE(strike->height(), 1.0);
        const QColor danger = theme.colors().value(QStringLiteral("danger")).value<QColor>();
        QCOMPARE(strike->property("color").value<QColor>(), danger);
        auto *heard = findItem(row, QStringLiteral("recordSpaceFixHeard"));
        QVERIFY(heard);
        QVERIFY(heard->property("color").value<QColor>() != danger);
        auto *arrow = findItem(row, QStringLiteral("recordSpaceFixArrow"));
        QVERIFY(arrow && arrow->isVisible());
        QCOMPARE(arrow->width(), 22.0);
        QCOMPARE(textOf(findItem(row, QStringLiteral("recordSpaceFixRight"))), QStringLiteral("Namma Metro"));

        row->setProperty("heard", QString());
        row->setProperty("written", QStringLiteral("Rhea"));
        row->setProperty("accessibleName", QString());
        QTest::qWait(10);
        QCOMPARE(accessibleText(row, QAccessible::Name), QStringLiteral("Rhea"));
        QVERIFY(!findItem(row, QStringLiteral("recordSpaceFixArrow"))->isVisible());
        row->setParentItem(nullptr);
        delete row;
    }

    void sectionLaysOutCardsAndEmitsClicks() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        RecordSpaceFacts facts;
        facts.now = at("2026-12-25T12:00:00Z");
        facts.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("K")};
        const QVariantMap space = recordSpaceView(facts);
        QQuickItem *section = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceSection.qml"),
                                         {{QStringLiteral("space"), space}}, QSize(800, 520));
        QVERIFY(section);
        QQuickWindow window;
        window.resize(800, 520);
        window.setColor(theme.background());
        section->setParentItem(createThemedHost(engine, window.contentItem(), 800, 520));
        window.show();
        QTest::qWait(40);

        auto *heading = findItem(section, QStringLiteral("recordSpaceHeading"));
        QVERIFY(heading);
        QCOMPARE(textOf(heading), QStringLiteral("Your space"));
        QCOMPARE(heading->y(), 28.0);
        QCOMPARE(accessibleText(heading, QAccessible::Name), QStringLiteral("Your space"));
        QCOMPARE(section->property("rowMinWidth").toInt(), 720);
        QVERIFY(section->property("wide").toBool());

        auto *voice = findItem(section, QStringLiteral("Record.Space.Voice"));
        auto *dictionary = findItem(section, QStringLiteral("Record.Space.Dictionary"));
        auto *styles = findItem(section, QStringLiteral("Record.Space.Styles"));
        QVERIFY(voice && dictionary && styles);
        QCOMPARE(voice->y(), dictionary->y());
        QCOMPARE(dictionary->y(), styles->y());
        QCOMPARE(dictionary->x(), voice->x() + voice->width() + 10);
        QCOMPARE(styles->x(), dictionary->x() + dictionary->width() + 10);
        QCOMPARE(accessibleText(voice, QAccessible::Name), QStringLiteral("Voice edit and Hey Kivi. Ask Kivi"));
        QCOMPARE(accessibleText(dictionary, QAccessible::Name), QStringLiteral("Dictionary. Your words"));
        QCOMPARE(accessibleText(styles, QAccessible::Name), QStringLiteral("Styles. Sound like you"));
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceName"))), QStringLiteral("Voice edit and Hey Kivi"));
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceBubbleText0"))),
                 QStringLiteral("Make this a short reply in Hindi"));
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceBubbleText1"))),
                 QStringLiteral("Turn this into bullets"));
        QCOMPARE(textOf(findItem(section, QStringLiteral("recordSpaceFixRight"))), QStringLiteral("Namma Metro"));
        auto *exampleLate = findItem(styles, QStringLiteral("recordStylesExampleText0"));
        auto *exampleMail = findItem(styles, QStringLiteral("recordStylesExampleText1"));
        QCOMPARE(textOf(exampleLate), QStringLiteral("running 5 min late"));
        QCOMPARE(textOf(exampleMail), QStringLiteral("Hi Ravi, running five minutes late."));
        const QFont exampleFont = exampleLate->property("font").value<QFont>();
        QVERIFY(exampleLate->width() + 1.0
                >= QFontMetricsF(exampleFont).horizontalAdvance(exampleLate->property("text").toString()));
        QVERIFY(exampleMail->width() + 1.0 >= exampleMail->property("contentWidth").toDouble());
        auto *voiceBubble = findItem(voice, QStringLiteral("recordVoiceBubbleText0"));
        QVERIFY(voiceBubble->width() + 1.0 >= voiceBubble->property("contentWidth").toDouble());
        QCOMPARE(textOf(findItem(styles, QStringLiteral("recordStylesFootText"))), QStringLiteral("Choose styles"));
        QVERIFY(findItem(dictionary, QStringLiteral("recordDictionaryPlus")));

        QSignalSpy cardSpy(section, SIGNAL(cardClicked(QString)));
        QSignalSpy footSpy(section, SIGNAL(footClicked(QString)));
        const QPoint voicePoint = voice->mapToScene(QPointF(24, 24)).toPoint();
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, voicePoint);
        QCOMPARE(cardSpy.count(), 1);
        QCOMPARE(cardSpy.at(0).at(0).toString(), QStringLiteral("Record.Space.Voice"));
        QCOMPARE(footSpy.count(), 0);

        auto *foot = findItem(voice, QStringLiteral("recordVoiceFoot"));
        QVERIFY(foot);
        QCOMPARE(accessibleText(foot, QAccessible::Name), QStringLiteral("How it works"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          foot->mapToScene(QPointF(foot->width() / 2, foot->height() / 2)).toPoint());
        QCOMPARE(footSpy.count(), 1);
        QCOMPARE(footSpy.at(0).at(0).toString(), QStringLiteral("Record.Space.Voice"));
        QCOMPARE(cardSpy.count(), 1);

        section->setWidth(719);
        QTest::qWait(20);
        QVERIFY(!section->property("wide").toBool());
        QCOMPARE(voice->x(), 0.0);
        QCOMPARE(dictionary->x(), 0.0);
        QCOMPARE(styles->x(), 0.0);
        QVERIFY(dictionary->y() >= voice->y() + voice->height() + 10 - 0.5);
        QVERIFY(styles->y() >= dictionary->y() + dictionary->height() + 10 - 0.5);

        section->setWidth(720);
        QTest::qWait(20);
        QVERIFY(section->property("wide").toBool());
        QCOMPARE(voice->y(), styles->y());

        section->setWidth(0);
        QTest::qWait(10);
        QVERIFY(section->property("wide").toBool());

        section->setParentItem(nullptr);
        delete section;
    }

    void cardsFollowStateAndReducedMotion() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        RecordSpaceFacts facts;
        facts.now = at("2026-12-25T12:00:00Z");
        facts.usedEdit = true;
        facts.editsToday = 2;
        facts.asksToday = 1;
        facts.stylesLoaded = true;
        facts.spokeToday = true;
        facts.night = false;
        facts.styles = {style(QStringLiteral("Email"), QStringLiteral("Email"), 2, {QStringLiteral("olk.exe")}),
                        style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 1,
                              {QStringLiteral("slack.exe")})};
        facts.words = {word(QStringLiteral("Rhea"), QStringLiteral("Riya"), false, "2026-11-02T00:00:00Z"),
                       word(QStringLiteral("Namma Metro"), QStringLiteral("nama metro"), false, "2026-11-01T00:00:00Z"),
                       word(QStringLiteral("Canon"), {}, false, "2026-11-03T00:00:00Z"),
                       word(QStringLiteral("Item"), QStringLiteral("item"), false, "2026-10-01T00:00:00Z")};
        const QVariantMap space = recordSpaceView(facts);
        QQuickItem *section = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceSection.qml"),
                                         {{QStringLiteral("space"), space}, {QStringLiteral("reduceMotion"), true}},
                                         QSize(860, 560));
        QVERIFY(section);
        QQuickWindow window;
        window.resize(860, 560);
        window.setColor(theme.background());
        section->setParentItem(createThemedHost(engine, window.contentItem(), 860, 560));
        window.show();
        QTest::qWait(30);

        auto *voice = findItem(section, QStringLiteral("Record.Space.Voice"));
        QVERIFY(voice);
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceEditsNumber"))), QStringLiteral("2"));
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceEditsCaption"))), QStringLiteral("voice edits"));
        QCOMPARE(textOf(findItem(voice, QStringLiteral("recordVoiceAsksCaption"))), QStringLiteral("Hey Kivi ask"));
        QCOMPARE(accessibleText(findItem(voice, QStringLiteral("recordVoiceEdits")), QAccessible::Name),
                 QStringLiteral("2 voice edits"));
        QCOMPARE(voice->property("pressAnimates").toBool(), false);
        QCOMPARE(voice->property("pressedScale").toDouble(), 0.985);

        auto *dictionary = findItem(section, QStringLiteral("Record.Space.Dictionary"));
        QVERIFY(dictionary);
        QCOMPARE(accessibleText(dictionary, QAccessible::Name), QStringLiteral("Dictionary. 4 words"));
        QCOMPARE(textOf(findItem(dictionary, QStringLiteral("recordDictionaryUnit"))), QStringLiteral("words"));
        QVERIFY(!findItem(dictionary, QStringLiteral("recordDictionaryFoot"))->isVisible());

        auto *styles = findItem(section, QStringLiteral("Record.Space.Styles"));
        QVERIFY(styles);
        QCOMPARE(styles->property("barMotionMs").toInt(), 0);
        auto *bar = findItem(styles, QStringLiteral("recordSpaceStylesBar"));
        QVERIFY(bar);
        QCOMPARE(bar->scale(), 1.0);
        QObject *grow = barGrowScale(bar);
        QVERIFY(grow);
        QCOMPARE(grow->property("xScale").toDouble(), 1.0);
        QCOMPARE(grow->property("yScale").toDouble(), 1.0);
        QCOMPARE(accessibleText(bar, QAccessible::Name), QStringLiteral("Email 67%, Work Messaging 33%"));
        QCOMPARE(textOf(findItem(styles, QStringLiteral("recordStylesLegendPercent0"))), QStringLiteral("67%"));
        QVERIFY(!findItem(styles, QStringLiteral("recordStylesFoot"))->isVisible());
        QVERIFY(!findItem(styles, QStringLiteral("recordStylesExampleText0")));

        styles->setProperty("reduceMotion", false);
        QTest::qWait(10);
        QCOMPARE(styles->property("barMotionMs").toInt(), 700);
        QCOMPARE(bar->scale(), 1.0);
        const double started = grow->property("xScale").toDouble();
        QVERIFY(started < 1.0);
        QCOMPARE(grow->property("yScale").toDouble(), 1.0);
        const QVector3D origin = grow->property("origin").value<QVector3D>();
        QCOMPARE(origin.x(), 0.0);
        QCOMPARE(origin.y(), bar->height() / 2.0);
        QTRY_VERIFY(grow->property("xScale").toDouble() > started);
        QCOMPARE(grow->property("yScale").toDouble(), 1.0);
        QCOMPARE(bar->scale(), 1.0);

        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, voice->mapToScene(QPointF(20, 20)).toPoint());
        QTRY_COMPARE(voice->scale(), 0.985);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, voice->mapToScene(QPointF(20, 20)).toPoint());

        section->setParentItem(nullptr);
        delete section;
    }

    void cardsKeepWindowsRadiiFeetAndBubbles() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));
        QCOMPARE(theme.radius(), 0);
        QVERIFY(theme.light());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        RecordSpaceFacts facts;
        facts.now = at("2026-12-25T12:00:00Z");
        facts.night = false;
        facts.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("K")};
        const QVariantMap space = recordSpaceView(facts);
        QQuickItem *section = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceSection.qml"),
                                         {{QStringLiteral("space"), space}, {QStringLiteral("reduceMotion"), true}},
                                         QSize(900, 560));
        QVERIFY(section);
        QQuickWindow window;
        window.resize(900, 560);
        window.setColor(theme.background());
        section->setParentItem(createThemedHost(engine, window.contentItem(), 900, 560));
        window.show();
        QTest::qWait(40);

        auto *voice = findItem(section, QStringLiteral("Record.Space.Voice"));
        auto *dictionary = findItem(section, QStringLiteral("Record.Space.Dictionary"));
        auto *styles = findItem(section, QStringLiteral("Record.Space.Styles"));
        QVERIFY(voice && dictionary && styles);
        QCOMPARE(voice->property("radius").toDouble(), 16.0);
        QCOMPARE(dictionary->property("radius").toDouble(), 16.0);
        QCOMPARE(styles->property("radius").toDouble(), 16.0);

        auto *voiceFoot = findItem(voice, QStringLiteral("recordVoiceFoot"));
        auto *dictionaryFoot = findItem(dictionary, QStringLiteral("recordDictionaryFoot"));
        auto *stylesFoot = findItem(styles, QStringLiteral("recordStylesFoot"));
        QVERIFY(voiceFoot && voiceFoot->isVisible());
        QVERIFY(dictionaryFoot && dictionaryFoot->isVisible());
        QVERIFY(stylesFoot && stylesFoot->isVisible());
        QCOMPARE(voiceFoot->height(), 28.0);
        QCOMPARE(dictionaryFoot->height(), 28.0);
        QCOMPARE(stylesFoot->height(), 28.0);
        QCOMPARE(voiceFoot->property("radius").toDouble(), 6.0);
        QCOMPARE(dictionaryFoot->property("radius").toDouble(), 6.0);
        QCOMPARE(stylesFoot->property("radius").toDouble(), 6.0);

        auto *bubble = findItem(voice, QStringLiteral("recordVoiceBubble0"));
        auto *bubbleText = findItem(voice, QStringLiteral("recordVoiceBubbleText0"));
        QVERIFY(bubble && bubbleText);
        QCOMPARE(bubble->property("color").value<QColor>(), QColor(0x06, 0x07, 0x0E));
        QCOMPARE(bubbleText->property("color").value<QColor>(), QColor(0xFA, 0xFA, 0xFA));
        QCOMPARE(bubble->property("radius").toDouble(), bubble->height() / 2.0);
        QCOMPARE(findItem(voice, QStringLiteral("recordVoiceBubble1"))->property("color").value<QColor>(),
                 QColor(0x06, 0x07, 0x0E));

        theme.setAppearance(QStringLiteral("dark"));
        QVERIFY(!theme.light());
        QTRY_COMPARE(bubble->property("color").value<QColor>(), QColor(0x30, 0x30, 0x30));
        QTRY_COMPARE(bubbleText->property("color").value<QColor>(), QColor(0xF5, 0xF5, 0xF5));
        QCOMPARE(bubble->property("radius").toDouble(), bubble->height() / 2.0);
        QCOMPARE(voice->property("radius").toDouble(), 16.0);
        QCOMPARE(voiceFoot->property("radius").toDouble(), 6.0);

        section->setParentItem(nullptr);
        delete section;
    }

    void stylesBarKeepsEndRadiiAndLegendGap() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);

        RecordSpaceFacts quiet;
        quiet.now = at("2026-12-25T12:00:00Z");
        quiet.night = false;
        quiet.stylesLoaded = true;
        quiet.spokeToday = false;
        quiet.styles = {style(QStringLiteral("Email"), QStringLiteral("Email"), 0, {QStringLiteral("olk.exe")})};
        quiet.appLabels.insert(QStringLiteral("olk.exe"), QStringLiteral("Outlook"));
        QQuickItem *quietCard = createItem(engine, QStringLiteral("qrc:/record/RecordStylesCard.qml"),
                                           {{QStringLiteral("cardState"),
                                             recordSpaceView(quiet).value(QStringLiteral("styles"))},
                                            {QStringLiteral("reduceMotion"), true}},
                                           QSize(280, 360));
        QVERIFY(quietCard);
        QQuickWindow quietWindow;
        quietWindow.resize(280, 360);
        quietWindow.setColor(theme.background());
        quietCard->setParentItem(createThemedHost(engine, quietWindow.contentItem(), 280, 360));
        quietWindow.show();
        QTest::qWait(40);
        auto *quietSub = findItem(quietCard, QStringLiteral("recordStylesSub"));
        auto *quietLegend = findItem(quietCard, QStringLiteral("recordStylesLegend0"));
        QVERIFY(quietSub && quietSub->isVisible());
        QVERIFY(quietLegend && quietLegend->isVisible());
        QVERIFY(!findItem(quietCard, QStringLiteral("recordSpaceStylesBar"))->isVisible());
        QVERIFY2(near(gapBetween(quietSub, quietLegend, quietCard), 14.0),
                 qPrintable(QString::number(gapBetween(quietSub, quietLegend, quietCard))));
        quietCard->setParentItem(nullptr);
        delete quietCard;

        RecordSpaceFacts today;
        today.now = at("2026-12-25T12:00:00Z");
        today.night = true;
        today.stylesLoaded = true;
        today.spokeToday = true;
        today.styles = {style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 3,
                              {QStringLiteral("slack.exe")}),
                        style(QStringLiteral("Email"), QStringLiteral("Email"), 2, {QStringLiteral("olk.exe")}),
                        style(QStringLiteral("Developer"), QStringLiteral("Developer"), 1,
                              {QStringLiteral("code.exe")})};
        QQuickItem *card = createItem(engine, QStringLiteral("qrc:/record/RecordStylesCard.qml"),
                                      {{QStringLiteral("cardState"),
                                        recordSpaceView(today).value(QStringLiteral("styles"))},
                                       {QStringLiteral("reduceMotion"), true}},
                                      QSize(280, 420));
        QVERIFY(card);
        QQuickWindow window;
        window.resize(280, 420);
        window.setColor(theme.background());
        card->setParentItem(createThemedHost(engine, window.contentItem(), 280, 420));
        window.show();
        QTest::qWait(40);

        auto *sub = findItem(card, QStringLiteral("recordStylesSub"));
        auto *bar = findItem(card, QStringLiteral("recordSpaceStylesBar"));
        auto *legend = findItem(card, QStringLiteral("recordStylesLegend0"));
        QVERIFY(sub && bar && legend);
        QVERIFY(bar->isVisible());
        QVERIFY2(near(gapBetween(sub, bar, card), 14.0),
                 qPrintable(QString::number(gapBetween(sub, bar, card))));
        QVERIFY2(near(gapBetween(bar, legend, card), 12.0),
                 qPrintable(QString::number(gapBetween(bar, legend, card))));

        auto *first = findItem(card, QStringLiteral("recordStylesSegment0"));
        auto *middle = findItem(card, QStringLiteral("recordStylesSegment1"));
        auto *last = findItem(card, QStringLiteral("recordStylesSegment2"));
        QVERIFY(first && middle && last);
        QCOMPARE(first->property("topLeftRadius").toDouble(), 5.0);
        QCOMPARE(first->property("bottomLeftRadius").toDouble(), 5.0);
        QCOMPARE(first->property("topRightRadius").toDouble(), 2.0);
        QCOMPARE(first->property("bottomRightRadius").toDouble(), 2.0);
        QCOMPARE(middle->property("topLeftRadius").toDouble(), 2.0);
        QCOMPARE(middle->property("topRightRadius").toDouble(), 2.0);
        QCOMPARE(middle->property("bottomRightRadius").toDouble(), 2.0);
        QCOMPARE(middle->property("bottomLeftRadius").toDouble(), 2.0);
        QCOMPARE(last->property("topLeftRadius").toDouble(), 2.0);
        QCOMPARE(last->property("bottomLeftRadius").toDouble(), 2.0);
        QCOMPARE(last->property("topRightRadius").toDouble(), 5.0);
        QCOMPARE(last->property("bottomRightRadius").toDouble(), 5.0);

        card->setParentItem(nullptr);
        delete card;
    }

    void fixRowGivesWrittenFirstShare() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QString longHeard = QStringLiteral("supercalifragilistic heard phrase that must ellipsize");
        const QString longWritten = QStringLiteral("antidisestablishmentarianism written word that must ellipsize");
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceFixRow.qml"),
                                     {{QStringLiteral("heard"), longHeard},
                                      {QStringLiteral("written"), longWritten},
                                      {QStringLiteral("spacing"), 6}},
                                     QSize(140, 24));
        QVERIFY(row);
        QQuickWindow window;
        window.resize(140, 24);
        window.setColor(theme.background());
        row->setParentItem(createThemedHost(engine, window.contentItem(), 140, 24));
        window.show();
        QTest::qWait(30);

        auto *heard = findItem(row, QStringLiteral("recordSpaceFixHeard"));
        auto *right = findItem(row, QStringLiteral("recordSpaceFixRight"));
        auto *arrow = findItem(row, QStringLiteral("recordSpaceFixArrow"));
        QVERIFY(heard && right && arrow);
        QCOMPARE(heard->property("elide").toInt(), int(Qt::ElideRight));
        QCOMPARE(right->property("elide").toInt(), int(Qt::ElideRight));
        const double heardNatural = heard->property("implicitWidth").toDouble();
        const double writtenNatural = right->property("implicitWidth").toDouble();
        QVERIFY(heardNatural > 140.0);
        QVERIFY(writtenNatural > 140.0);
        const double reserved = 2.0 * 6.0 + 22.0;
        const double writtenSlot = std::min(writtenNatural, std::max(0.0, 140.0 - reserved));
        const double heardSlot = std::min(heardNatural, std::max(0.0, 140.0 - reserved - writtenSlot));
        QVERIFY(writtenSlot > 40.0);
        QVERIFY(heardSlot < 1.0);
        QVERIFY2(near(right->width(), writtenSlot), qPrintable(QString::number(right->width())));
        QVERIFY2(near(heard->width(), heardSlot), qPrintable(QString::number(heard->width())));
        QVERIFY(right->mapToItem(row, QPointF(right->width(), 0)).x() <= row->width() + 0.5);
        QVERIFY(arrow->mapToItem(row, QPointF(arrow->width(), 0)).x() <= row->width() + 0.5);
        row->setParentItem(nullptr);
        delete row;

        QQuickItem *shortWritten = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceFixRow.qml"),
                                              {{QStringLiteral("heard"), longHeard},
                                               {QStringLiteral("written"), QStringLiteral("Ok")},
                                               {QStringLiteral("spacing"), 8}},
                                              QSize(220, 24));
        QVERIFY(shortWritten);
        QQuickWindow shortWindow;
        shortWindow.resize(220, 24);
        shortWindow.setColor(theme.background());
        shortWritten->setParentItem(createThemedHost(engine, shortWindow.contentItem(), 220, 24));
        shortWindow.show();
        QTest::qWait(30);
        auto *shortHeard = findItem(shortWritten, QStringLiteral("recordSpaceFixHeard"));
        auto *shortRight = findItem(shortWritten, QStringLiteral("recordSpaceFixRight"));
        QVERIFY(shortHeard && shortRight);
        const double shortNatural = shortRight->property("implicitWidth").toDouble();
        const double shortHeardNatural = shortHeard->property("implicitWidth").toDouble();
        const double shortReserved = 2.0 * 8.0 + 22.0;
        const double shortWrittenSlot = std::min(shortNatural, std::max(0.0, 220.0 - shortReserved));
        const double shortHeardSlot =
            std::min(shortHeardNatural, std::max(0.0, 220.0 - shortReserved - shortWrittenSlot));
        QVERIFY(shortNatural < shortWrittenSlot + 1.0);
        QVERIFY(shortHeardNatural > shortHeardSlot + 10.0);
        QVERIFY2(near(shortRight->width(), shortNatural), qPrintable(QString::number(shortRight->width())));
        QVERIFY2(near(shortHeard->width(), shortHeardSlot), qPrintable(QString::number(shortHeard->width())));
        QVERIFY(shortRight->mapToItem(shortWritten, QPointF(shortRight->width(), 0)).x()
                <= shortWritten->width() + 0.5);
        shortWritten->setParentItem(nullptr);
        delete shortWritten;

        QVariantMap fix;
        fix.insert(QStringLiteral("heard"), longHeard);
        fix.insert(QStringLiteral("right"), longWritten);
        fix.insert(QStringLiteral("spacing"), 6);
        fix.insert(QStringLiteral("accessibleName"),
                   QStringLiteral("Kivi heard ") + longHeard + QStringLiteral(" and writes ") + longWritten);
        fix.insert(QStringLiteral("tip"),
                   QStringLiteral("Kivi heard \u201c") + longHeard + QStringLiteral("\u201d and now writes ")
                       + longWritten);
        QVariantMap cardState;
        cardState.insert(QStringLiteral("id"), QStringLiteral("Record.Space.Dictionary"));
        cardState.insert(QStringLiteral("name"), QStringLiteral("Dictionary"));
        cardState.insert(QStringLiteral("headline"), QStringLiteral("Your words"));
        cardState.insert(QStringLiteral("sub"), QStringLiteral("Kivi spells names and phrases your way"));
        cardState.insert(QStringLiteral("mode"), QStringLiteral("empty"));
        cardState.insert(QStringLiteral("fixes"), QVariantList{fix});
        cardState.insert(QStringLiteral("foot"), QStringLiteral("Add word"));
        QQuickItem *card = createItem(engine, QStringLiteral("qrc:/record/RecordDictionaryCard.qml"),
                                      {{QStringLiteral("cardState"), cardState}}, QSize(240, 280));
        QVERIFY(card);
        QQuickWindow cardWindow;
        cardWindow.resize(240, 280);
        cardWindow.setColor(theme.background());
        card->setParentItem(createThemedHost(engine, cardWindow.contentItem(), 240, 280));
        cardWindow.show();
        QTest::qWait(40);
        auto *cardFix = findItem(card, QStringLiteral("recordDictionaryFix0"));
        auto *cardRight = findItem(card, QStringLiteral("recordSpaceFixRight"));
        QVERIFY(cardFix && cardRight);
        QCOMPARE(accessibleText(cardFix, QAccessible::Name),
                 QStringLiteral("Kivi heard ") + longHeard + QStringLiteral(" and writes ") + longWritten);
        QCOMPARE(cardFix->property("tip").toString(),
                 QStringLiteral("Kivi heard \u201c") + longHeard + QStringLiteral("\u201d and now writes ")
                     + longWritten);
        QVERIFY(cardFix->width() <= card->width() - 16.0 + 0.5);
        QVERIFY2(cardRight->mapToItem(card, QPointF(cardRight->width(), 0)).x() <= card->width() - 16.0 + 0.5,
                 qPrintable(QString::number(cardRight->mapToItem(card, QPointF(cardRight->width(), 0)).x())));
        card->setParentItem(nullptr);
        delete card;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/record"));
        const QDateTime now = at("2026-12-25T12:00:00Z");

        auto paint = [&](const QString &name, const QString &mode, const RecordSpaceFacts &facts, const QSize &size,
                         bool motion) {
            QTemporaryDir themeDir;
            Theme theme(themeDir.path());
            theme.setAppearance(mode);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
            QVariantMap space = recordSpaceView(facts);
            QQuickItem *section = createItem(engine, QStringLiteral("qrc:/record/RecordSpaceSection.qml"),
                                             {{QStringLiteral("space"), space}, {QStringLiteral("reduceMotion"), motion}},
                                             size);
            QVERIFY(section);
            QQuickWindow window;
            window.resize(size);
            window.setColor(theme.background());
            section->setParentItem(createThemedHost(engine, window.contentItem(), size.width(), size.height()));
            window.show();
            QTest::qWait(80);
            const int height = qCeil(section->implicitHeight()) + 8;
            window.resize(size.width(), height);
            section->setWidth(size.width());
            section->setHeight(height);
            QTest::qWait(120);
            QVERIFY(window.grabWindow().save(dir + QStringLiteral("/record/") + name));
            section->setParentItem(nullptr);
            delete section;
        };

        RecordSpaceFacts empty;
        empty.now = now;
        empty.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("K")};
        empty.night = true;
        paint(QStringLiteral("space-wide-dark-empty.png"), QStringLiteral("dark"), empty, QSize(960, 460), true);

        RecordSpaceFacts used;
        used.now = now;
        used.night = true;
        used.usedEdit = true;
        used.usedHey = true;
        used.editsToday = 12;
        used.asksToday = 3;
        used.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("K")};
        used.stylesLoaded = true;
        used.spokeToday = true;
        used.styles = {style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 8,
                             {QStringLiteral("slack.exe"), QStringLiteral("teams.exe")}),
                       style(QStringLiteral("Email"), QStringLiteral("Email"), 3, {QStringLiteral("olk.exe")}),
                       style(QStringLiteral("Developer"), QStringLiteral("Developer"), 1, {QStringLiteral("code.exe")})};
        used.appLabels.insert(QStringLiteral("slack.exe"), QStringLiteral("Slack"));
        used.appLabels.insert(QStringLiteral("teams.exe"), QStringLiteral("Teams"));
        used.appLabels.insert(QStringLiteral("olk.exe"), QStringLiteral("Outlook"));
        used.words = {word(QStringLiteral("Rhea"), QStringLiteral("Riya"), true, "2026-12-24T08:00:00Z"),
                      word(QStringLiteral("Namma Metro"), QStringLiteral("nama metro"), true, "2026-12-22T08:00:00Z"),
                      word(QStringLiteral("Canon"), QStringLiteral("cannon"), true, "2026-12-20T08:00:00Z")};
        paint(QStringLiteral("space-wide-dark-used.png"), QStringLiteral("dark"), used, QSize(960, 520), true);

        RecordSpaceFacts seeded;
        seeded.now = now;
        seeded.night = false;
        seeded.heyKiviKeys = {QStringLiteral("Ctrl"), QStringLiteral("K")};
        seeded.words = {word(QStringLiteral("Namma Metro"), QStringLiteral("nama metro"), false, "2026-11-01T00:00:00Z"),
                        word(QStringLiteral("Rhea"), QStringLiteral("Riya"), false, "2026-11-02T00:00:00Z")};
        seeded.stylesLoaded = true;
        seeded.styles = {style(QStringLiteral("Email"), QStringLiteral("Email"), 0, {QStringLiteral("olk.exe")}),
                         style(QStringLiteral("Work Messaging"), QStringLiteral("Work Messaging"), 0,
                               {QStringLiteral("slack.exe")})};
        seeded.appLabels.insert(QStringLiteral("olk.exe"), QStringLiteral("Outlook"));
        seeded.appLabels.insert(QStringLiteral("slack.exe"), QStringLiteral("Slack"));
        paint(QStringLiteral("space-narrow-light.png"), QStringLiteral("light"), seeded, QSize(420, 980), true);
    }
};

QTEST_MAIN(RecordSpaceUiTests)
#include "record_space_ui_tests.moc"
