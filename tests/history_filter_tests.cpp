#include "ui/models/historyfilter.h"

#include <QLocale>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

using namespace kivi::ui;
using namespace Qt::StringLiterals;

namespace {

const QDate kToday(2026, 12, 25);

HistoryTake takeOn(const QDate &day, const QString &text = u"note"_s) {
    HistoryTake take;
    take.id = u"t"_s;
    take.appKey = u"slack"_s;
    take.createdAt = QDateTime(day, QTime(12, 0), QTimeZone(QTimeZone::LocalTime));
    take.formattedText = text;
    take.rawText = text;
    return take;
}

HistoryFilter windowed(HistoryWindow window, HistorySpan span = {}) {
    return HistoryFilter(kToday, {}, {}, std::nullopt, window, span);
}

} // namespace

class HistoryFilterTests : public QObject {
    Q_OBJECT

private slots:
    void init() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void allTimeMatchesAnyDay() {
        const HistoryFilter filter = windowed(HistoryWindow::AllTime);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-400))));
        QVERIFY(filter.matches(takeOn(kToday.addDays(2))));
        QCOMPARE(filter.title(), u"Any time"_s);
    }

    void todayMatchesOnlyThatDay() {
        const HistoryFilter filter = windowed(HistoryWindow::Today);
        QVERIFY(filter.matches(takeOn(kToday)));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-1))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(1))));
        QCOMPARE(filter.title(), u"Today"_s);
    }

    void yesterdayMatchesOnlyTheDayBefore() {
        const HistoryFilter filter = windowed(HistoryWindow::Yesterday);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-1))));
        QVERIFY(!filter.matches(takeOn(kToday)));
        QCOMPARE(filter.title(), u"Yesterday"_s);
    }

    void last7DaysIncludesTheSixthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last7Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-6))));
        QVERIFY(filter.matches(takeOn(kToday)));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-7))));
        QCOMPARE(filter.title(), u"Last 7 days"_s);
    }

    void last30DaysIncludesTheTwentyNinthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last30Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-29))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-30))));
        QCOMPARE(filter.title(), u"Last 30 days"_s);
    }

    void last90DaysIncludesTheEightyNinthDayBack() {
        const HistoryFilter filter = windowed(HistoryWindow::Last90Days);
        QVERIFY(filter.matches(takeOn(kToday.addDays(-89))));
        QVERIFY(!filter.matches(takeOn(kToday.addDays(-90))));
        QCOMPARE(filter.title(), u"Last 90 days"_s);
    }

    void customRangeIsInclusive() {
        const HistorySpan span{QDate(2026, 12, 20), QDate(2026, 12, 24)};
        const HistoryFilter filter = windowed(HistoryWindow::Custom, span);
        QVERIFY(filter.matches(takeOn(span.start)));
        QVERIFY(filter.matches(takeOn(span.end)));
        QVERIFY(!filter.matches(takeOn(span.start.addDays(-1))));
        QVERIFY(!filter.matches(takeOn(span.end.addDays(1))));
        QCOMPARE(filter.title(), u"Dec 20 \u2013 24"_s);
    }

    void invertedCustomRangeMatchesOrderedDays() {
        const HistoryFilter filter = windowed(HistoryWindow::Custom, {QDate(2026, 12, 24), QDate(2026, 12, 20)});
        QVERIFY(filter.matches(takeOn(QDate(2026, 12, 20))));
        QVERIFY(filter.matches(takeOn(QDate(2026, 12, 24))));
        QVERIFY(!filter.matches(takeOn(QDate(2026, 12, 19))));
        QVERIFY(!filter.matches(takeOn(QDate(2026, 12, 25))));
        QCOMPARE(filter.title(), u"Dec 20 \u2013 24"_s);
    }

    void missingCustomDateDoesNotRestrict() {
        const HistoryFilter filter = windowed(HistoryWindow::Custom, {QDate(), QDate(2026, 12, 20)});
        QVERIFY(filter.matches(takeOn(QDate(2020, 1, 1))));
        QCOMPARE(filter.title(), u"Any time"_s);
    }

    void takeOutsideTheWindowDoesNotMatch() {
        HistoryTake take = takeOn(kToday.addDays(-8), u"quarterly report"_s);
        const HistoryFilter filter(kToday, u"report"_s, {}, std::nullopt, HistoryWindow::Last7Days);
        QVERIFY(!filter.matches(take));
        take.createdAt = QDateTime(kToday, QTime(12, 0), QTimeZone(QTimeZone::LocalTime));
        QVERIFY(filter.matches(take));
    }

    void queryIsCapped() {
        const QString kept(512, u'a');
        const HistoryFilter filter(kToday, kept + u" zebra"_s);
        QVERIFY(filter.matches(takeOn(kToday, kept)));
        QVERIFY(!filter.matches(takeOn(kToday, u"zebra"_s)));
    }

    void searchKeepsFourLongestWords() {
        const HistoryFilter filter(kToday, u"one two three four five six"_s);
        QVERIFY(filter.matches(takeOn(kToday, u"one three four five"_s)));
        QVERIFY(!filter.matches(takeOn(kToday, u"one two three four"_s)));
    }

    void searchFoldsApostrophes() {
        const HistoryFilter filter(kToday, u"don’t panic"_s);
        QVERIFY(filter.matches(takeOn(kToday, u"don't panic"_s)));
    }

    void searchDropsStopWords() {
        const HistoryFilter filter(kToday, u"Please show me the quarterly report"_s);
        QVERIFY(filter.matches(takeOn(kToday, u"Quarterly report for the team"_s)));
        QVERIFY(!filter.matches(takeOn(kToday, u"Please show me"_s)));
    }

    void cafeMatchesAccentedCafe() {
        QVERIFY(HistoryFilter(kToday, u"cafe"_s).matches(takeOn(kToday, u"café"_s)));
    }

    void appKeyMustMatch() {
        HistoryTake take = takeOn(kToday);
        take.appKey = u"slack"_s;
        QVERIFY(HistoryFilter(kToday, {}, u"slack"_s).matches(take));
        QVERIFY(!HistoryFilter(kToday, {}, u"chrome"_s).matches(take));
    }

    void appKeyIgnoresCase() {
        HistoryTake take = takeOn(kToday);
        take.appKey = u"Slack"_s;
        QVERIFY(HistoryFilter(kToday, {}, u"slack"_s).matches(take));
    }

    void kindMustMatch() {
        HistoryTake edit = takeOn(kToday);
        edit.kind = HistoryKind::Edit;
        QVERIFY(HistoryFilter(kToday, {}, {}, HistoryKind::Edit).matches(edit));
        QVERIFY(!HistoryFilter(kToday, {}, {}, HistoryKind::Dictation).matches(edit));
        QVERIFY(!HistoryFilter(kToday, {}, {}, HistoryKind::HeyKivi).matches(edit));
    }

    void heyKiviAskIsSearched() {
        HistoryTake ask = takeOn(kToday, u"unrelated"_s);
        ask.kind = HistoryKind::HeyKivi;
        ask.conversationAsk = u"summarize the report"_s;
        QVERIFY(HistoryFilter(kToday, u"report"_s).matches(ask));
        ask.kind = HistoryKind::Dictation;
        QVERIFY(!HistoryFilter(kToday, u"report"_s).matches(ask));
    }

    void statusOnlyWordMatchesConversation() {
        HistoryTake take = takeOn(kToday, u"unrelated"_s);
        take.kind = HistoryKind::HeyKivi;
        take.conversationStatusText = u"needs a detail"_s;
        QVERIFY(HistoryFilter(kToday, u"detail"_s).matches(take));
        take.kind = HistoryKind::Dictation;
        QVERIFY(!HistoryFilter(kToday, u"detail"_s).matches(take));
    }

    void editAskIsSearched() {
        HistoryTake take = takeOn(kToday, u"unrelated"_s);
        take.kind = HistoryKind::Edit;
        take.conversationAsk = u"rewrite the agenda"_s;
        QVERIFY(HistoryFilter(kToday, u"agenda"_s).matches(take));
    }

    void dayFirstForSwedishAndFrenchCanada() {
        const HistorySpan span{QDate(2026, 12, 3), QDate(2026, 12, 7)};
        const QList<QLocale> locales{QLocale(QLocale::Swedish, QLocale::Sweden),
                                     QLocale(QLocale::French, QLocale::Canada)};
        for (const QLocale &locale : locales) {
            QLocale::setDefault(locale);
            QCOMPARE(QLocale().dateFormat(QLocale::ShortFormat), u"yyyy-MM-dd"_s);
            const HistoryFilter filter = windowed(HistoryWindow::Custom, span);
            const QString month = QLocale().monthName(12, QLocale::ShortFormat);
            QCOMPARE(filter.title(), u"3 \u2013 7 %1"_s.arg(month));
        }
    }

    void monthFirstForUs() {
        const HistoryFilter range = windowed(HistoryWindow::Custom, {QDate(2026, 12, 3), QDate(2026, 12, 7)});
        QCOMPARE(range.title(), u"Dec 3 \u2013 7"_s);
        const HistoryFilter oneDay = windowed(HistoryWindow::Custom, {QDate(2026, 12, 3), QDate(2026, 12, 3)});
        QCOMPARE(oneDay.title(), u"Dec 3"_s);
        const HistoryFilter months = windowed(HistoryWindow::Custom, {QDate(2026, 11, 28), QDate(2026, 12, 3)});
        QCOMPARE(months.title(), u"Nov 28 \u2013 Dec 3"_s);
        const HistoryFilter older = windowed(HistoryWindow::Custom, {QDate(2025, 12, 3), QDate(2025, 12, 7)});
        QCOMPARE(older.title(), u"Dec 3, 2025 \u2013 Dec 7, 2025"_s);
    }

    void yearFirstShortDateIsNotDayFirst() {
        QLocale::setDefault(QLocale(QLocale::Lithuanian, QLocale::Lithuania));
        QCOMPARE(QLocale().dateFormat(QLocale::ShortFormat), u"yyyy-MM-dd"_s);
        const HistoryFilter filter = windowed(HistoryWindow::Custom, {QDate(2026, 12, 3), QDate(2026, 12, 7)});
        const QString month = QLocale().monthName(12, QLocale::ShortFormat);
        QCOMPARE(filter.title(), u"%1 3 \u2013 7"_s.arg(month));
    }
};

QTEST_GUILESS_MAIN(HistoryFilterTests)
#include "history_filter_tests.moc"
