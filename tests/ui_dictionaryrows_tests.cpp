#include "ui/models/dictionaryrows.h"

#include <QtTest>

using namespace Qt::StringLiterals;
using kivi::ui::DictionaryFilter;

namespace {

DictionaryFilter::Term nammaMetro() {
    DictionaryFilter::Term term;
    term.id = u"w1"_s;
    term.term = u"Namma Metro"_s;
    term.note = u"  Bengaluru metro "_s;
    term.forms = {u"nama metro"_s, u"Nama Metro"_s, u"namma metros"_s};
    term.categories = {DictionaryFilter::Category::Places, DictionaryFilter::Category::Entities};
    term.origin = DictionaryFilter::Origin::Taught;
    return term;
}

QStringList column(const QVariantList &menu, const QString &key) {
    QStringList values;
    for (const QVariant &entry : menu)
        values.append(entry.toMap().value(key).toString());
    return values;
}

} // namespace

class DictionaryRowsTests : public QObject {
    Q_OBJECT

private slots:
    void chipCarriesItsTextsAndBothPalettes() {
        const QLocale previous;
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        const QVariantMap chip = kivi::ui::dictionaryChipMap(DictionaryFilter::Category::Entities, 1234);
        QLocale::setDefault(previous);
        QCOMPARE(chip.value(u"category"_s).toInt(), int(DictionaryFilter::Category::Entities));
        QCOMPARE(chip.value(u"label"_s).toString(), u"Entities"_s);
        QCOMPARE(chip.value(u"about"_s).toString(),
                 u"Organizations, products, projects, and named works such as documents and courses."_s);
        QCOMPARE(chip.value(u"count"_s).toString(), u"1.234"_s);
        const QVariantMap light = chip.value(u"light"_s).toMap();
        QCOMPARE(light.value(u"chip"_s).toString(), u"#FEF5CA"_s);
        QCOMPARE(light.value(u"ink"_s).toString(), u"#64550E"_s);
        QCOMPARE(light.value(u"icon"_s).toString(), u"#B08400"_s);
        QCOMPARE(light.value(u"hover"_s).toString(), u"#8CFEF5CA"_s);
        QCOMPARE(light.value(u"rim"_s).toString(), u"#5964550E"_s);
        const QVariantMap dark = chip.value(u"dark"_s).toMap();
        QCOMPARE(dark.value(u"chip"_s).toString(), u"#33FCE57A"_s);
        QCOMPARE(dark.value(u"ink"_s).toString(), u"#FCE57A"_s);
        QCOMPARE(dark.value(u"icon"_s).toString(), u"#FCE57A"_s);
        QCOMPARE(dark.value(u"hover"_s).toString(), u"#1FFCE57A"_s);
        QCOMPARE(dark.value(u"rim"_s).toString(), u"#59FCE57A"_s);
    }

    void everyCategoryHasItsColors_data() {
        QTest::addColumn<int>("category");
        QTest::addColumn<QString>("light");
        QTest::addColumn<QString>("lightInk");
        QTest::addColumn<QString>("dark");
        QTest::addColumn<QString>("darkInk");
        const auto row = [](const char *name, DictionaryFilter::Category category, const char *light,
                            const char *lightInk, const char *dark, const char *darkInk) {
            QTest::newRow(name) << int(category) << QString::fromLatin1(light) << QString::fromLatin1(lightInk)
                                << QString::fromLatin1(dark) << QString::fromLatin1(darkInk);
        };
        using Category = DictionaryFilter::Category;
        row("people", Category::People, "#FFDED6", "#8F3721", "#33FF7A59", "#FF7A59");
        row("entities", Category::Entities, "#FEF5CA", "#64550E", "#33FCE57A", "#FCE57A");
        row("shorthand", Category::Shorthand, "#FCE1EE", "#93255C", "#30FF54A2", "#FF95C6");
        row("specialist", Category::Specialist, "#D6F1FB", "#0A5D7B", "#3330BCED", "#30BCED");
        row("places", Category::Places, "#CFD7CE", "#254922", "#2E34C88C", "#5DBE86");
        row("contact", Category::Contact, "#EDE7FB", "#5D479E", "#33E0D2FF", "#E0D2FF");
        row("other", Category::Other, "#EFE4D8", "#6B4A2E", "#408A5A34", "#C9A27E");
    }

    void everyCategoryHasItsColors() {
        QFETCH(int, category);
        const QVariantMap chip = kivi::ui::dictionaryChipMap(DictionaryFilter::Category(category), 0);
        QTEST(chip.value(u"light"_s).toMap().value(u"chip"_s).toString(), "light");
        QTEST(chip.value(u"light"_s).toMap().value(u"ink"_s).toString(), "lightInk");
        QTEST(chip.value(u"dark"_s).toMap().value(u"chip"_s).toString(), "dark");
        QTEST(chip.value(u"dark"_s).toMap().value(u"ink"_s).toString(), "darkInk");
    }

    void sortMenuListsTheOrdersWithTheChosenOneChecked() {
        const QVariantList menu = kivi::ui::dictionarySortMenu(DictionaryFilter::Order::Frequent, true);
        QCOMPARE(column(menu, u"title"_s),
                 QStringList({u"Recently added"_s, u"A\u2013Z"_s, u"Frequently used"_s, u"Taught by you"_s,
                              u"Learned by Kivi"_s}));
        QCOMPARE(column(menu, u"order"_s), QStringList({u"0"_s, u"1"_s, u"2"_s, u"3"_s, u"4"_s}));
        QCOMPARE(column(menu, u"checked"_s),
                 QStringList({u"false"_s, u"false"_s, u"true"_s, u"false"_s, u"false"_s}));
        QCOMPARE(column(menu, u"enabled"_s),
                 QStringList({u"true"_s, u"true"_s, u"true"_s, u"true"_s, u"true"_s}));
    }

    void anOrderThatNeedsMetadataWaitsForIt() {
        const QVariantList without = kivi::ui::dictionarySortMenu(DictionaryFilter::Order::Taught, false);
        QCOMPARE(column(without, u"enabled"_s),
                 QStringList({u"true"_s, u"true"_s, u"false"_s, u"false"_s, u"false"_s}));
        QCOMPARE(column(without, u"checked"_s),
                 QStringList({u"true"_s, u"false"_s, u"false"_s, u"false"_s, u"false"_s}));

        const QVariantList back = kivi::ui::dictionarySortMenu(DictionaryFilter::Order::Taught, true);
        QCOMPARE(column(back, u"checked"_s),
                 QStringList({u"false"_s, u"false"_s, u"false"_s, u"true"_s, u"false"_s}));

        const QVariantList alphabetical = kivi::ui::dictionarySortMenu(DictionaryFilter::Order::Alphabetical, false);
        QCOMPARE(column(alphabetical, u"checked"_s),
                 QStringList({u"false"_s, u"true"_s, u"false"_s, u"false"_s, u"false"_s}));
    }

    void rowShowsItsTermFormsAndLeadCategory() {
        const QVariantMap row = kivi::ui::dictionaryRowMap(nammaMetro());
        QCOMPARE(row.value(u"id"_s).toString(), u"w1"_s);
        QCOMPARE(row.value(u"term"_s).toString(), u"Namma Metro"_s);
        QCOMPARE(row.value(u"category"_s).toInt(), int(DictionaryFilter::Category::Places));
        QCOMPARE(row.value(u"categoryHint"_s).toString(), u"Places, Entities"_s);
        QCOMPARE(row.value(u"forms"_s).toStringList(),
                 QStringList({u"\u201Cnama metro\u201D"_s, u"\u201Cnamma metros\u201D"_s}));
        QCOMPARE(row.value(u"moreForms"_s).toInt(), 0);
        QCOMPARE(row.value(u"light"_s).toMap().value(u"chip"_s).toString(), u"#CFD7CE"_s);
        QCOMPARE(row.value(u"dark"_s).toMap().value(u"chip"_s).toString(), u"#2E34C88C"_s);
    }

    void rowShowsFourFormsAndCountsTheRest() {
        DictionaryFilter::Term term = nammaMetro();
        term.forms = {u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"e"_s, u"f"_s};
        const QVariantMap row = kivi::ui::dictionaryRowMap(term);
        QCOMPARE(row.value(u"forms"_s).toStringList().size(), 4);
        QCOMPARE(row.value(u"moreForms"_s).toInt(), 2);
        QVERIFY(row.value(u"name"_s).toString().contains(u"Wrong forms: a, b, c, d, e, f"_s));
    }

    void rowSpeaksWhatItShows() {
        const QVariantMap row = kivi::ui::dictionaryRowMap(nammaMetro());
        QCOMPARE(row.value(u"name"_s).toString(),
                 u"Namma Metro. Bengaluru metro. Wrong forms: nama metro, namma metros. Places, Entities. "
                 "Taught by you"_s);
        QCOMPARE(row.value(u"help"_s).toString(), u"Opens this term to edit"_s);
        QVERIFY(row.value(u"learnedHint"_s).toString().isEmpty());
        QVERIFY(row.value(u"teamHint"_s).toString().isEmpty());
        QVERIFY(row.value(u"importedHint"_s).toString().isEmpty());
    }

    void learnedSharedAndImportedRowsSayWhy() {
        DictionaryFilter::Term term;
        term.id = u"w5"_s;
        term.term = u"Canon"_s;
        term.origin = DictionaryFilter::Origin::Learned;
        term.readOnly = true;
        term.imported = true;
        const QVariantMap row = kivi::ui::dictionaryRowMap(term);
        QCOMPARE(row.value(u"category"_s).toInt(), int(DictionaryFilter::Category::Other));
        QVERIFY(row.value(u"forms"_s).toStringList().isEmpty());
        QCOMPARE(row.value(u"name"_s).toString(),
                 u"Canon. Other. Learned by Kivi. Team term. Imported from Wispr Flow"_s);
        QCOMPARE(row.value(u"help"_s).toString(), u"Opens this team term"_s);
        QCOMPARE(row.value(u"learnedHint"_s).toString(), u"Learned by Kivi"_s);
        QCOMPARE(row.value(u"teamHint"_s).toString(), u"Team term"_s);
        QCOMPARE(row.value(u"importedHint"_s).toString(), u"Imported from Wispr Flow"_s);
    }
};

QTEST_GUILESS_MAIN(DictionaryRowsTests)
#include "ui_dictionaryrows_tests.moc"
