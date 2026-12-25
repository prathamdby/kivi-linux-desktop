#include "ui/models/historyfilter.h"
#include "ui/models/text.h"

#include <QLocale>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

#include <algorithm>

using namespace kivi::ui;
using namespace Qt::StringLiterals;

namespace {

const QDate kToday(2026, 12, 25);

HistoryTake takeOn(const QDate &day, const QTime &time = QTime(12, 0)) {
    HistoryTake take;
    take.id = u"t"_s;
    take.appKey = u"slack"_s;
    take.createdAt = QDateTime(day, time, QTimeZone(QTimeZone::LocalTime));
    take.formattedText = u"note"_s;
    take.rawText = u"note"_s;
    return take;
}

HistoryFilter windowed(HistoryWindow window, HistorySpan span = {}) {
    return HistoryFilter(kToday, {}, {}, window, span);
}

HistoryTake appTake(const QString &id, const QString &app, const QDate &day, const QString &text,
                    HistoryKind kind = HistoryKind::Dictation) {
    HistoryTake take = takeOn(day);
    take.id = id;
    take.appName = app;
    take.appKey = app.toLower();
    take.formattedText = text;
    take.rawText = text;
    take.kind = kind;
    return take;
}

QVector<HistoryTake> mixed() {
    return {appTake(u"a"_s, u"Slack"_s, kToday, u"Quarterly report"_s),
            appTake(u"b"_s, u"Chrome"_s, kToday.addDays(-1), u"Draft email"_s, HistoryKind::Edit),
            appTake(u"c"_s, u"Slack"_s, kToday.addDays(-5), u"Old note"_s),
            appTake(u"d"_s, u"Notes"_s, kToday.addDays(-7), u"Summary of the report"_s, HistoryKind::HeyKivi)};
}

QStringList ids(const QVector<HistoryTake> &takes) {
    QStringList list;
    for (const HistoryTake &take : takes)
        list.append(take.id);
    return list;
}

} // namespace

class HistoryFilterTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void allTimeMatchesAnyDay() {
        const HistoryFilter filter = windowed(HistoryWindow::AllTime);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-400))));
        QVERIFY(filter.matches(takeOn(kToday.addDays(2))));
    }

    void todayMatchesOnlyThatLocalDay() {
        const HistoryFilter filter = windowed(HistoryWindow::Today);
        QVERIFY(filter.matches(takeOn(kToday, QTime(0, 0))));
        QVERIFY(filter.matches(takeOn(kToday, QTime(23, 59))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(1), QTime(0, 0))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-1))));
    }

    void yesterdayMatchesOnlyTheDayBefore() {
        const HistoryFilter filter = windowed(HistoryWindow::Yesterday);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-1), QTime(0, 0))));
        QVERIFY(filter.matches(takeOn(kToday.addDays(-1), QTime(23, 59))));
        QVERIFY(!filter.matches(takeOn(kToday, QTime(0, 0))));
    }

    void last7DaysIncludesTheSixthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last7Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-6))));
        QVERIFY(filter.matches(takeOn(kToday)));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-7))));
    }

    void last30DaysIncludesTheTwentyNinthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last30Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-29))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-30))));
    }

    void last90DaysIncludesTheEightyNinthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last90Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-89))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-90))));
    }

    void customRangeIsInclusiveAndAnInvertedSpanIsOrdered() {
        const HistorySpan span{QDate(2026, 12, 20), QDate(2026, 12, 24)};
        const HistoryFilter filter = windowed(HistoryWindow::Custom, span);
        QVERIFY(filter.matches(takeOn(span.start, QTime(0, 0))));
        QVERIFY(filter.matches(takeOn(span.end, QTime(23, 59))));
        QVERIFY(!filter.matches(takeOn(span.start.addDays(-1))));
        QVERIFY(!filter.matches(takeOn(span.end.addDays(1), QTime(0, 0))));

        const HistoryFilter inverted = windowed(HistoryWindow::Custom, {QDate(2026, 12, 24), QDate(2026, 12, 20)});
        QVERIFY(inverted.matches(takeOn(QDate(2026, 12, 20))));
        QVERIFY(inverted.matches(takeOn(QDate(2026, 12, 24))));
        QVERIFY(!inverted.matches(takeOn(QDate(2026, 12, 19))));
        QVERIFY(!inverted.matches(takeOn(QDate(2026, 12, 25))));
    }

    void missingCustomDateDoesNotRestrict() {
        const HistoryFilter filter = windowed(HistoryWindow::Custom, {QDate(), QDate(2026, 12, 20)});
        QVERIFY(filter.matches(takeOn(QDate(2020, 1, 1))));
        QVERIFY(windowed(HistoryWindow::Custom).matches(takeOn(QDate(2020, 1, 1))));
    }

    void invalidTodayUsesTheCurrentDate() {
        const QDate today = QDate::currentDate();
        const HistoryFilter filter(QDate(), {}, {}, HistoryWindow::Today);
        QVERIFY(filter.matches(takeOn(today)));
        QVERIFY(!filter.matches(takeOn(today.addDays(-1))));
    }

    void appKeyAndKindMustMatch() {
        HistoryTake take = takeOn(kToday);
        take.appKey = u"Slack"_s;
        QVERIFY(HistoryFilter(kToday, {u"slack"_s}).matches(take));
        QVERIFY(!HistoryFilter(kToday, {u"chrome"_s}).matches(take));
        QVERIFY(HistoryFilter(kToday).matches(take));

        take.kind = HistoryKind::Edit;
        QVERIFY(HistoryFilter(kToday, {}, {HistoryKind::Edit}).matches(take));
        QVERIFY(!HistoryFilter(kToday, {}, {HistoryKind::Dictation}).matches(take));
        QVERIFY(!HistoryFilter(kToday, {}, {HistoryKind::HeyKivi}).matches(take));
    }

    void severalAppsAndKindsNarrowTogether() {
        const QVector<HistoryTake> takes = mixed();
        const HistoryFilter apps(kToday, {u"slack"_s, u"chrome"_s});
        QCOMPARE(ids(apps.apply(takes)), (QStringList{u"a"_s, u"b"_s, u"c"_s}));
        const HistoryFilter both(kToday, {u"slack"_s, u"chrome"_s}, {HistoryKind::Edit, HistoryKind::HeyKivi});
        QCOMPARE(ids(both.apply(takes)), QStringList{u"b"_s});
    }

    void applyKeepsWhatTheSearchFindsNewestFirst() {
        QVector<HistoryTake> takes = mixed();
        std::reverse(takes.begin(), takes.end());
        QCOMPARE(ids(HistoryFilter(kToday).apply(takes)), (QStringList{u"a"_s, u"b"_s, u"c"_s, u"d"_s}));
        QCOMPARE(ids(HistoryFilter(kToday).apply(takes, HistorySearch(u"report"_s))), (QStringList{u"a"_s, u"d"_s}));
    }

    void searchAloneAndAHalfPickedRangeAreNotActiveFilters() {
        QVERIFY(!HistoryFilter(kToday).active());
        QVERIFY(!windowed(HistoryWindow::Custom, {QDate(2026, 12, 3), {}}).active());
        QVERIFY(windowed(HistoryWindow::Today).active());
        QVERIFY(HistoryFilter(kToday, {u"slack"_s}).active());
    }

    void eachMenuCountsWhatTheOtherChoicesKeep() {
        const HistoryFacets facets = HistoryFilter(kToday, {}, {HistoryKind::Dictation}).facets(mixed());
        QCOMPARE(facets.kinds.size(), 3);
        QCOMPARE(facets.kinds.at(0).count, 2);
        QCOMPARE(facets.kinds.at(1).count, 1);
        QCOMPARE(facets.kinds.at(2).count, 1);
        QVERIFY(facets.kinds.at(0).selected);
        QCOMPARE(facets.apps.size(), 1);
        QCOMPARE(facets.apps.at(0).label, u"Slack"_s);
        QCOMPARE(facets.apps.at(0).letterText, u"S"_s);
        QCOMPARE(facets.apps.at(0).count, 2);
        const HistoryFacets chrome = HistoryFilter(kToday, {u"chrome"_s}).facets(mixed());
        QCOMPARE(chrome.kinds.at(0).count, 0);
        QCOMPARE(chrome.kinds.at(1).count, 1);
        const HistoryFacets all = HistoryFilter(kToday).facets(mixed());
        QCOMPARE(all.apps.size(), 3);
        QCOMPARE(all.apps.at(0).label, u"Slack"_s);
        QCOMPARE(all.apps.at(1).label, u"Chrome"_s);
    }

    void aChosenAppStaysInTheMenuWhenNothingIsLeftForIt() {
        const HistoryFacets facets = HistoryFilter(kToday, {u"org.gnome.TextEditor"_s}).facets(mixed());
        const HistoryAppFacet last = facets.apps.last();
        QCOMPARE(last.label, u"Text Editor"_s);
        QCOMPARE(last.count, 0);
        QVERIFY(last.selected);
    }

    void takesWithoutAnAppIdAreOneUnknownApp() {
        HistoryTake take = takeOn(kToday);
        take.appKey.clear();
        QCOMPARE(HistoryFilter(kToday).facets({take}).apps.at(0).label, u"Unknown app"_s);
    }

    void pillsNameTheChoiceOrCountIt() {
        const auto pills = [](const QStringList &apps, const QVector<HistoryKind> &kinds) {
            const HistoryFacets facets = HistoryFilter(kToday, apps, kinds).facets(mixed());
            return QStringList{shown(facets.appPill), shown(facets.typePill)};
        };
        QCOMPARE(pills({}, {}), (QStringList{u"All apps"_s, u"All types"_s}));
        QCOMPARE(pills({u"chrome"_s}, {HistoryKind::Edit}), (QStringList{u"Chrome"_s, u"Voice edit"_s}));
        QCOMPARE(pills({u"chrome"_s, u"slack"_s}, {HistoryKind::Edit, HistoryKind::HeyKivi}),
                 (QStringList{u"2 apps"_s, u"2 types"_s}));
    }

    void theAppMenuCanBeSearched() {
        const QVector<HistoryAppFacet> apps = HistoryFilter(kToday).facets(mixed()).apps;
        QCOMPARE(HistoryFilter::findApps(apps, u" chro "_s).size(), 1);
        QCOMPARE(HistoryFilter::findApps(apps, QString()).size(), 3);
    }

    void matchesAreCountedOnlyWhileSearchingOrFiltering() {
        const HistoryFilter plain(kToday);
        QVERIFY(plain.matchCount(3, u"  "_s).isEmpty());
        QCOMPARE(plain.matchCount(1, u"report"_s).english(), u"1 take"_s);
        QCOMPARE(windowed(HistoryWindow::Today).matchCount(3, QString()).english(), u"3 takes"_s);
    }

    void anEmptyListSaysWhyItIsEmpty() {
        const HistoryEmpty search = HistoryFilter(kToday).empty(u"foo"_s, false);
        QCOMPARE(search.title.english(), u"No takes match \u201cfoo\u201d"_s);
        QCOMPARE(search.subtitle.english(), u"Try fewer words, or clear the filters."_s);
        QVERIFY(search.showsGlyph && !search.showsClear);
        QVERIFY(windowed(HistoryWindow::Today).empty(u"foo"_s, false).showsClear);

        const HistoryEmpty filters = HistoryFilter(kToday, {u"slack"_s}).empty(QString(), false);
        QCOMPARE(filters.kind, HistoryEmptyKind::Filters);
        QCOMPARE(filters.title.english(), u"No takes match these filters"_s);
        QVERIFY(filters.showsClear);

        const HistoryEmpty range = windowed(HistoryWindow::Today).empty(QString(), false);
        QCOMPARE(range.title.english(), u"No takes in this range"_s);
        QVERIFY(range.showsClear);

        const HistoryEmpty failed = windowed(HistoryWindow::Today).empty(u"foo"_s, true);
        QCOMPARE(failed.title.english(), u"Couldn\u2019t load History"_s);
        QVERIFY(failed.showsRetry && !failed.showsClear);

        const HistoryEmpty first = HistoryFilter(kToday).empty(QString(), false, u"Ctrl+Alt+Space"_s);
        QCOMPARE(first.kind, HistoryEmptyKind::FirstRun);
        QCOMPARE(first.title.english(), u"Your takes land here"_s);
        QCOMPARE(shown(first.body), u"Hold Ctrl+Alt+Space and talk in any app. Every take is saved here, ready to "
                                    "search, copy or fix."_s);
        QCOMPARE(first.action.english(), u"Try your first take"_s);
        QVERIFY(!first.showsClear && !first.showsGlyph);
        QVERIFY(shown(HistoryFilter(kToday).empty(QString(), false).body).startsWith(u"Hold your Kivi key and"_s));
        QCOMPARE(historyEmptyMap(first).value(u"action"_s).toString(), u"Try your first take"_s);
    }

    void presetsHaveTitles() {
        const QList<std::pair<HistoryWindow, QString>> titles{
            {HistoryWindow::AllTime, u"Any time"_s},       {HistoryWindow::Today, u"Today"_s},
            {HistoryWindow::Yesterday, u"Yesterday"_s},    {HistoryWindow::Last7Days, u"Last 7 days"_s},
            {HistoryWindow::Last30Days, u"Last 30 days"_s}, {HistoryWindow::Last90Days, u"Last 90 days"_s},
            {HistoryWindow::Custom, u"Any time"_s},
        };
        for (const auto &[window, title] : titles)
            QCOMPARE(shown(HistoryFilter::title(window)), title);
    }

    void aCustomRangeTitleFollowsTheLocale() {
        const HistorySpan span{QDate(2026, 12, 7), QDate(2026, 12, 3)};
        const auto title = [&](const QLocale &locale) {
            QLocale::setDefault(locale);
            return shown(HistoryFilter::title(HistoryWindow::Custom, span, kToday));
        };
        const auto december = [] { return QLocale().monthName(12, QLocale::ShortFormat); };
        QCOMPARE(title(QLocale(QLocale::English, QLocale::UnitedStates)), u"Dec 3 \u2013 7"_s);
        const QString swedish = title(QLocale(QLocale::Swedish, QLocale::Sweden));
        QCOMPARE(swedish, u"3 \u2013 7 %1"_s.arg(december()));
        const QString canadian = title(QLocale(QLocale::French, QLocale::Canada));
        QCOMPARE(canadian, u"3 \u2013 7 %1"_s.arg(december()));
        const QString lithuanian = title(QLocale(QLocale::Lithuanian, QLocale::Lithuania));
        QCOMPARE(lithuanian, u"%1 3 \u2013 7"_s.arg(december()));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }
};

QTEST_GUILESS_MAIN(HistoryFilterTests)
#include "history_filter_tests.moc"
