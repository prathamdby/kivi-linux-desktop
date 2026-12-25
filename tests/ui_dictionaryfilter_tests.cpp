#include "ui/models/dictionaryfilter.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTranslator>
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

class Danish : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char *, const char *source, const char *, int) const override {
        return QByteArray(source) == "Places" ? QStringLiteral("Steder") : QString();
    }
};

} // namespace

class DictionaryFilterTests : public QObject {
    Q_OBJECT

private slots:
    void compatibilityFormsSortApartButAreFound() {
        const DictionaryFilter filter;
        const QString superscript = QStringLiteral("x") + QChar(0x00B2);
        const QString circled = QString(QChar(0x2460));
        const QString ligature = QString(QChar(0xFB01)) + QStringLiteral("le");
        QVERIFY(filter.compare(superscript, QStringLiteral("x2")) != 0);
        QVERIFY(filter.compare(circled, QStringLiteral("1")) != 0);

        const auto found = [&](const QString &word, const QString &query) {
            DictionaryFilter::Term item;
            item.id = QStringLiteral("s");
            item.term = word;
            return filter.keep({item}, query, {}, DictionaryFilter::Order::Recent).rows.size() == 1;
        };
        QVERIFY(found(superscript, QStringLiteral("x2")));
        QVERIFY(found(circled, QStringLiteral("1")));
        QVERIFY(found(ligature, QStringLiteral("file")));
        QVERIFY(found(QStringLiteral("file"), ligature));
    }

    void searchReadsCurlyApostrophesAsStraight() {
        const DictionaryFilter filter;
        DictionaryFilter::Term item;
        item.id = QStringLiteral("o");
        item.term = QStringLiteral("O") + QChar(0x2019) + QStringLiteral("Brien");
        item.note = QChar(0x2018) + QStringLiteral("quoted") + QChar(0x2019);
        QCOMPARE(filter.keep({item}, QStringLiteral("o'brien 'quoted'"), {}, DictionaryFilter::Order::Recent).rows.size(),
                 1);
    }

    void queryMatchesTheTranslatedCategoryLabel() {
        Danish danish;
        QCoreApplication::installTranslator(&danish);
        const DictionaryFilter filter;
        const DictionaryFilter::Term places =
            term(QStringLiteral("p"), QStringLiteral("Metro"), DictionaryFilter::Category::Places,
                 DictionaryFilter::Origin::None, 0, QString());
        const auto translated = filter.keep({places}, QStringLiteral("steder"), {}, DictionaryFilter::Order::Recent);
        const auto english = filter.keep({places}, QStringLiteral("places"), {}, DictionaryFilter::Order::Recent);
        QCoreApplication::removeTranslator(&danish);
        QCOMPARE(ids(translated), QStringList({QStringLiteral("p")}));
        QCOMPARE(ids(english), QStringList({QStringLiteral("p")}));
    }

    void alphabeticalFollowsTheLocale() {
        const LocaleGuard english(QLocale(QLocale::English, QLocale::UnitedStates));
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("z"), QStringLiteral("Zurich"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("o"), QString::fromUtf8("Øresund"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("l"), QString::fromUtf8("Łukasz"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("m"), QStringLiteral("Mira"), DictionaryFilter::Category::Other,
                 DictionaryFilter::Origin::None, 0, QString()),
        };
        QCOMPARE(ids(DictionaryFilter().keep(items, QString(), {}, DictionaryFilter::Order::Alphabetical)),
                 QStringList({QStringLiteral("l"), QStringLiteral("m"), QStringLiteral("o"), QStringLiteral("z")}));
    }

    void categoriesHaveTheirAboutSentence() {
        using Category = DictionaryFilter::Category;
        const auto about = [](Category category) { return DictionaryFilter::about(category).english(); };
        QCOMPARE(about(Category::People),
                 QStringLiteral("Names of people, fictional characters, bots, and AI assistants."));
        QCOMPARE(about(Category::Entities),
                 QStringLiteral("Organizations, products, projects, and named works such as documents and courses."));
        QCOMPARE(about(Category::Shorthand),
                 QStringLiteral("Expressions, greetings, conversational shorthand, and preferred Roman spellings."));
        QCOMPARE(about(Category::Specialist),
                 QStringLiteral("Specialist vocabulary from your work, studies, or interests."));
        QCOMPARE(about(Category::Places), QStringLiteral("Cities, neighborhoods, landmarks, and other locations."));
        QCOMPARE(about(Category::Contact),
                 QStringLiteral("Emails, phone numbers, usernames, handles, URLs, and postal addresses."));
        QCOMPARE(about(Category::Other),
                 QString::fromUtf8("Terms that don’t fit in any particular category."));
    }

    void severalCategoriesKeepTheirUnion() {
        const QList<DictionaryFilter::Term> items{
            term(QStringLiteral("p"), QStringLiteral("Metro"), DictionaryFilter::Category::Places,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("h"), QStringLiteral("Rhea"), DictionaryFilter::Category::People,
                 DictionaryFilter::Origin::None, 0, QString()),
            term(QStringLiteral("s"), QStringLiteral("Kernel"), DictionaryFilter::Category::Specialist,
                 DictionaryFilter::Origin::None, 0, QString()),
        };
        const auto kept = DictionaryFilter().keep(
            items, QString(), {DictionaryFilter::Category::People, DictionaryFilter::Category::Specialist},
            DictionaryFilter::Order::Alphabetical);
        QCOMPARE(ids(kept), QStringList({QStringLiteral("s"), QStringLiteral("h")}));
        QCOMPARE(kept.all, 3);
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

    void aLetterOfItsOwnSortsWhereTheLanguagePutsIt() {
        const LocaleGuard danish(QLocale(QLocale::Danish, QLocale::Denmark));
        const DictionaryFilter filter;
        QVERIFY(filter.compare(QStringLiteral("Århus"), QStringLiteral("Zebra")) > 0);
        QCOMPARE(filter.compare(QStringLiteral("Café"), QStringLiteral("cafe")), 0);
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

    void wireValueReadsCategory() {
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("people")), DictionaryFilter::Category::People);
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("slang_and_acronyms")),
                 DictionaryFilter::Category::Shorthand);
        QCOMPARE(DictionaryFilter::categoryFromWire(QStringLiteral("technical_terms")),
                 DictionaryFilter::Category::Specialist);
        QVERIFY(!DictionaryFilter::categoryFromWire(QStringLiteral("People")));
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

    void fullwidthDigitSortsAsTextAndEqualTermsUseId() {
        const DictionaryFilter filter;
        DictionaryFilter::Term ten;
        ten.id = QStringLiteral("ten");
        ten.term = QStringLiteral("A10");
        DictionaryFilter::Term full;
        full.id = QStringLiteral("full");
        full.term = QString(QLatin1Char('A')) + QChar(0xFF12);
        DictionaryFilter::Term cafe;
        cafe.id = QStringLiteral("b");
        cafe.term = QStringLiteral("cafe");
        DictionaryFilter::Term accented;
        accented.id = QStringLiteral("a");
        accented.term = QStringLiteral("Café");
        QCOMPARE(ids(filter.keep({ten, full, cafe, accented}, {}, {}, DictionaryFilter::Order::Alphabetical)),
                 QStringList({QStringLiteral("ten"), QStringLiteral("full"), QStringLiteral("a"),
                              QStringLiteral("b")}));
    }

    void otherIsNotCountedBesideAnotherCategory() {
        DictionaryFilter::Term item;
        item.id = QStringLiteral("m");
        item.term = QStringLiteral("Metro");
        item.categories = {DictionaryFilter::Category::Places, DictionaryFilter::Category::Other,
                           DictionaryFilter::Category::Places};
        const DictionaryFilter::Kept kept =
            DictionaryFilter().keep({item}, {}, {}, DictionaryFilter::Order::Recent);
        QCOMPARE(kept.count(DictionaryFilter::Category::Places), 1);
        QCOMPARE(kept.count(DictionaryFilter::Category::Other), 0);
        QCOMPARE(kept.all, 1);
    }

    void queryMatchesTheEnglishCategoryLabel() {
        const DictionaryFilter filter;
        const DictionaryFilter::Term places =
            term(QStringLiteral("p"), QStringLiteral("Metro"), DictionaryFilter::Category::Places,
                 DictionaryFilter::Origin::None, 0, QString());
        const DictionaryFilter::Term people =
            term(QStringLiteral("h"), QStringLiteral("Ada"), DictionaryFilter::Category::People,
                 DictionaryFilter::Origin::None, 0, QString());
        QCOMPARE(ids(filter.keep({places, people}, QStringLiteral("places"), {}, DictionaryFilter::Order::Recent)),
                 QStringList{QStringLiteral("p")});
    }
};

QTEST_GUILESS_MAIN(DictionaryFilterTests)
#include "ui_dictionaryfilter_tests.moc"
