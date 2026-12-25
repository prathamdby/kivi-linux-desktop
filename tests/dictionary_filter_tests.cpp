#include "ui/models/dictionaryfilter.h"

#include <QDateTime>
#include <QLocale>

#include <QtTest>

using kivi::ui::DictionaryFilter;

namespace {

class LocaleGuard {
public:
    explicit LocaleGuard(const QLocale &locale) : m_previous(QLocale()) { QLocale::setDefault(locale); }
    ~LocaleGuard() { QLocale::setDefault(m_previous); }

private:
    QLocale m_previous;
};

DictionaryFilter::Term term(const QString &id, const QString &word, DictionaryFilter::Category category,
                            DictionaryFilter::Origin origin, int usage, const QString &added) {
    DictionaryFilter::Term item;
    item.id = id;
    item.term = word;
    item.categories = {category};
    item.origin = origin;
    item.usage = usage;
    if (!added.isEmpty())
        item.addedAt = QDateTime::fromString(added, Qt::ISODate);
    return item;
}

QStringList ids(const DictionaryFilter::Kept &kept) {
    QStringList result;
    for (const DictionaryFilter::Term &item : kept.rows)
        result.append(item.id);
    return result;
}

} // namespace

class DictionaryFilterTests : public QObject {
    Q_OBJECT

private slots:
    void superscriptTwoDoesNotMatchDigitTwo() {
        const DictionaryFilter filter;
        const QString superscript = QStringLiteral("x") + QChar(0x00B2);
        QVERIFY(filter.compare(superscript, QStringLiteral("x2")) != 0);

        DictionaryFilter::Term item;
        item.id = QStringLiteral("s");
        item.term = superscript;
        QCOMPARE(filter.keep({item}, QStringLiteral("x2"), {}, DictionaryFilter::Order::Recent).rows.size(), 0);
    }

    void circledOneDoesNotMatchDigitOne() {
        const DictionaryFilter filter;
        const QString circled = QString(QChar(0x2460));
        QVERIFY(filter.compare(circled, QStringLiteral("1")) != 0);

        DictionaryFilter::Term item;
        item.id = QStringLiteral("c");
        item.term = circled;
        QCOMPARE(filter.keep({item}, QStringLiteral("1"), {}, DictionaryFilter::Order::Recent).rows.size(), 0);
    }

    void turkishDotlessIDoesNotMatchDottedI() {
        const LocaleGuard turkish(QLocale(QLocale::Turkish, QLocale::Turkey));
        const DictionaryFilter filter;
        QVERIFY(filter.compare(QStringLiteral("I"), QStringLiteral("i")) != 0);
        QCOMPARE(filter.heardForms({QStringLiteral("I"), QStringLiteral("i")}),
                 QStringList({QStringLiteral("I"), QStringLiteral("i")}));
    }

    void spacedAdityaDoesNotCollapse() {
        const DictionaryFilter filter;
        QCOMPARE(filter.heardForms({QStringLiteral("Aditya"), QStringLiteral(" Aditya"),
                                    QStringLiteral("  Aditya  ")}),
                 QStringList({QStringLiteral("Aditya"), QStringLiteral(" Aditya"),
                              QStringLiteral("  Aditya  ")}));
    }

    void blankHeardFormIsDropped() {
        const DictionaryFilter filter;
        QCOMPARE(filter.heardForms({QString(), QStringLiteral(" "), QStringLiteral("\t"), QStringLiteral("Aditya"),
                                    QStringLiteral("aditya")}),
                 QStringList({QStringLiteral("Aditya")}));
    }

    void accentedLetterMatchesBase() {
        const DictionaryFilter filter;
        QCOMPARE(filter.compare(QStringLiteral("Café"), QStringLiteral("cafe")), 0);
        QCOMPARE(filter.compare(QString(QChar(0xFF21)), QStringLiteral("A")), 0);

        DictionaryFilter::Term item;
        item.id = QStringLiteral("z");
        item.term = QStringLiteral("Zürich");
        QCOMPARE(ids(filter.keep({item}, QStringLiteral("zurich"), {}, DictionaryFilter::Order::Recent)),
                 QStringList({QStringLiteral("z")}));
    }

    void queryKeepsAWrongForm() {
        const DictionaryFilter filter;
        DictionaryFilter::Term item = term(QStringLiteral("w1"), QStringLiteral("Namma Metro"),
                                           DictionaryFilter::Category::Places, DictionaryFilter::Origin::Taught, 1,
                                           QStringLiteral("2020-01-02T00:00:00Z"));
        item.note = QStringLiteral("Bengaluru");
        item.forms = {QStringLiteral("nama metro")};
        QCOMPARE(ids(filter.keep({item}, QStringLiteral("nama"), {}, DictionaryFilter::Order::Recent)),
                 QStringList({QStringLiteral("w1")}));
        QCOMPARE(ids(filter.keep({item}, QStringLiteral("metro bengaluru"), {}, DictionaryFilter::Order::Recent)),
                 QStringList({QStringLiteral("w1")}));
        QCOMPARE(filter.keep({item}, QStringLiteral("metro missing"), {}, DictionaryFilter::Order::Recent).rows.size(),
                 0);
    }

    void categoryKeepsSelectedAndCountsTheRest() {
        const DictionaryFilter filter;
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("a"), QStringLiteral("Alpha"), DictionaryFilter::Category::Places,
                 DictionaryFilter::Origin::Taught, 1, QStringLiteral("2020-01-03T00:00:00Z")),
            term(QStringLiteral("b"), QStringLiteral("Beta"), DictionaryFilter::Category::People,
                 DictionaryFilter::Origin::Learned, 5, QStringLiteral("2020-01-01T00:00:00Z")),
            term(QStringLiteral("c"), QStringLiteral("Gamma"), DictionaryFilter::Category::Places,
                 DictionaryFilter::Origin::Taught, 5, QStringLiteral("2020-01-02T00:00:00Z")),
        };
        const DictionaryFilter::Kept kept =
            filter.keep(items, QString(), {DictionaryFilter::Category::People}, DictionaryFilter::Order::Recent);
        QCOMPARE(kept.all, 3);
        QCOMPARE(kept.count(DictionaryFilter::Category::Places), 2);
        QCOMPARE(kept.count(DictionaryFilter::Category::People), 1);
        QCOMPARE(ids(kept), QStringList({QStringLiteral("b")}));

        DictionaryFilter::Term unlabeled;
        unlabeled.id = QStringLiteral("o");
        unlabeled.term = QStringLiteral("Orphan");
        const DictionaryFilter::Kept other =
            filter.keep({unlabeled}, QStringLiteral("other"), {}, DictionaryFilter::Order::Recent);
        QCOMPARE(ids(other), QStringList({QStringLiteral("o")}));
    }

    void alphabeticalPutsTwoBeforeTen() {
        const DictionaryFilter filter;
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("a"), QStringLiteral("item 10"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("c"), QStringLiteral("Item 02"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("b"), QStringLiteral("Item 2"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
        };
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Alphabetical)),
                 QStringList({QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("a")}));
    }

    void frequentUsesUsageThenAdded() {
        const DictionaryFilter filter;
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("old"), QStringLiteral("Old"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::Taught, 9, QStringLiteral("2020-01-01T00:00:00Z")),
            term(QStringLiteral("new"), QStringLiteral("New"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::Learned, 1, QStringLiteral("2020-01-03T00:00:00Z")),
            term(QStringLiteral("mid"), QStringLiteral("Mid"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::Taught, 9, QStringLiteral("2020-01-02T00:00:00Z")),
        };
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Frequent)),
                 QStringList({QStringLiteral("mid"), QStringLiteral("old"), QStringLiteral("new")}));
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Taught)),
                 QStringList({QStringLiteral("mid"), QStringLiteral("old")}));
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Learned)),
                 QStringList({QStringLiteral("new")}));
    }

    void missingMetadataFallsBackToRecent() {
        const DictionaryFilter filter;
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("old"), QStringLiteral("Old"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::Taught, 9, QStringLiteral("2020-01-01T00:00:00Z")),
            term(QStringLiteral("new"), QStringLiteral("New"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::Learned, 1, QStringLiteral("2020-01-03T00:00:00Z")),
        };
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Frequent, false)),
                 QStringList({QStringLiteral("new"), QStringLiteral("old")}));
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Taught, false)),
                 QStringList({QStringLiteral("new"), QStringLiteral("old")}));
        QCOMPARE(ids(filter.keep(items, QString(), {}, DictionaryFilter::Order::Alphabetical, false)),
                 QStringList({QStringLiteral("new"), QStringLiteral("old")}));
    }

    void wireValueReadsCategoryAndOrder() {
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("people")), DictionaryFilter::Category::People);
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("slang_and_acronyms")),
                 DictionaryFilter::Category::Shorthand);
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("technical_terms")),
                 DictionaryFilter::Category::Specialist);
        QVERIFY(!DictionaryFilter::categoryFromWire(QStringLiteral("People")));
        QCOMPARE(DictionaryFilter::orderFromWire(QStringLiteral("recent")), DictionaryFilter::Order::Recent);
        QCOMPARE(DictionaryFilter::orderFromWire(QStringLiteral("alphabetical")),
                 DictionaryFilter::Order::Alphabetical);
        QVERIFY(!DictionaryFilter::orderFromWire(QStringLiteral("newest")));
        QCOMPARE(DictionaryFilter::originFromWire(QStringLiteral("manual")), DictionaryFilter::Origin::Taught);
        QCOMPARE(DictionaryFilter::originFromWire(QStringLiteral("kivi")), DictionaryFilter::Origin::Learned);
        QVERIFY(!DictionaryFilter::originFromWire(QStringLiteral("user")));
        QCOMPARE(DictionaryFilter::normalized({DictionaryFilter::Category::People, DictionaryFilter::Category::People,
                                               DictionaryFilter::Category::Other}),
                 QList<DictionaryFilter::Category>({DictionaryFilter::Category::People}));
        QCOMPARE(DictionaryFilter::normalized({}),
                 QList<DictionaryFilter::Category>({DictionaryFilter::Category::Other}));
        QCOMPARE(DictionaryFilter::label(DictionaryFilter::Category::Shorthand).english(),
                 QStringLiteral("Shorthand & phrases"));
        QCOMPARE(DictionaryFilter::label(DictionaryFilter::Category::Specialist).english(),
                 QStringLiteral("Specialist terms"));
    }
};

QTEST_GUILESS_MAIN(DictionaryFilterTests)
#include "dictionary_filter_tests.moc"
