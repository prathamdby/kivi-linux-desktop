#include "ui/models/historycalendar.h"
#include "ui/models/text.h"

#include <QtTest>

using namespace kivi::ui;
using namespace Qt::StringLiterals;

namespace {

const QDate kToday(2026, 12, 25);
const QDate kMonth(2026, 12, 1);

const HistoryDayCell *cellOn(const HistoryMonthGrid &grid, const QDate &day) {
    for (const HistoryDayCell &cell : grid.cells) {
        if (cell.day == day)
            return &cell;
    }
    return nullptr;
}

} // namespace

class HistoryCalendarTests : public QObject {
    Q_OBJECT

private slots:
    void monthListsOnlyItsOwnDays() {
        const QLocale unitedStates(QLocale::English, QLocale::UnitedStates);
        const HistoryMonthGrid grid = HistoryCalendar::month(kMonth, kToday, {}, unitedStates);
        QCOMPARE(grid.cells.size(), 31);
        QCOMPARE(grid.month, kMonth);
        QCOMPARE(grid.title, u"December 2026"_s);
        QVERIFY(!grid.canGoForward);
        QVERIFY(HistoryCalendar::month(QDate(2026, 11, 1), kToday, {}, unitedStates).canGoForward);

        const HistoryDayCell *first = cellOn(grid, kMonth);
        QVERIFY(first);
        QCOMPARE(first->column, 2);
        QVERIFY(first->inMonth);
        QVERIFY(!first->future);

        const HistoryDayCell *today = cellOn(grid, kToday);
        QVERIFY(today);
        QVERIFY(!today->future);
        const HistoryDayCell *tomorrow = cellOn(grid, kToday.addDays(1));
        QVERIFY(tomorrow);
        QVERIFY(tomorrow->future);

        const QLocale britain(QLocale::English, QLocale::UnitedKingdom);
        QCOMPARE(cellOn(HistoryCalendar::month(kMonth, kToday, {}, britain), kMonth)->column, 1);
    }

    void rangeMarksTheEndsAndTheDaysBetween() {
        const HistoryRangePick range{QDate(2026, 12, 20), QDate(2026, 12, 24)};
        const HistoryMonthGrid grid = HistoryCalendar::month(kMonth, kToday, range);
        QVERIFY(cellOn(grid, QDate(2026, 12, 20))->rangeStart);
        QVERIFY(cellOn(grid, QDate(2026, 12, 24))->rangeEnd);
        QVERIFY(cellOn(grid, QDate(2026, 12, 22))->inRange);
        QVERIFY(!cellOn(grid, QDate(2026, 12, 19))->inRange);

        const HistoryMonthGrid anchor = HistoryCalendar::month(kMonth, kToday, {QDate(2026, 12, 20), {}});
        QVERIFY(cellOn(anchor, QDate(2026, 12, 20))->rangeStart);
        QVERIFY(cellOn(anchor, QDate(2026, 12, 20))->rangeEnd);
        QVERIFY(!cellOn(anchor, QDate(2026, 12, 20))->inRange);
    }

    void pickAndHoverBuildAnOrderedRange() {
        const HistoryRangePick current{QDate(2026, 12, 10), {}};
        const HistoryRangePick unchanged = HistoryCalendar::pick(current, QDate());
        QCOMPARE(unchanged.start, current.start);
        QCOMPARE(unchanged.end, current.end);
        QCOMPARE(unchanged.mark, current.mark);
        const HistoryRangePick committed{QDate(2026, 12, 1), QDate(2026, 12, 3), HistoryRangeMark::Committed};
        QCOMPARE(HistoryCalendar::pick(committed, QDate(2026, 12, 10)).start, committed.start);

        const HistoryRangePick chosen = HistoryCalendar::pick(current, QDate(2026, 12, 8));
        QCOMPARE(chosen.start, QDate(2026, 12, 8));
        QCOMPARE(chosen.end, QDate(2026, 12, 10));
        QCOMPARE(chosen.mark, HistoryRangeMark::Committed);

        const HistoryRangePick started = HistoryCalendar::pick({}, QDate(2026, 12, 26));
        QCOMPARE(started.start, QDate(2026, 12, 26));
        QVERIFY(!started.end.isValid());

        const HistoryRangePick preview = HistoryCalendar::hover(QDate(2026, 12, 20), QDate(2026, 12, 10));
        QCOMPARE(preview.start, QDate(2026, 12, 10));
        QCOMPARE(preview.end, QDate(2026, 12, 20));
        QCOMPARE(preview.mark, HistoryRangeMark::Preview);
        QCOMPARE(HistoryCalendar::hover(QDate(2026, 12, 20), QDate(2026, 12, 20)).mark, HistoryRangeMark::Set);
    }

    void keysMoveInsideTodayAndIgnoreChords() {
        auto expect = [](QDate focus, int key, int modifiers, QDate day) {
            const std::optional<QDate> moved = HistoryCalendar::move(focus, key, modifiers, kToday);
            return moved && *moved == day;
        };
        QVERIFY(!HistoryCalendar::move(kToday, Qt::Key_Left, Qt::AltModifier, kToday));
        QVERIFY(!HistoryCalendar::move(kToday, Qt::Key_Left, Qt::ControlModifier, kToday));
        QVERIFY(!HistoryCalendar::move(kToday, Qt::Key_Left, Qt::MetaModifier, kToday));
        QVERIFY(expect(kToday, Qt::Key_Left, Qt::ShiftModifier, kToday.addDays(-1)));
        QVERIFY(expect(kToday, Qt::Key_Right, 0, kToday));
        QVERIFY(expect(kToday, Qt::Key_Left, 0, kToday.addDays(-1)));
        QVERIFY(expect(QDate(2026, 12, 20), Qt::Key_Down, 0, kToday));
        QVERIFY(expect(QDate(2026, 12, 3), Qt::Key_Up, 0, QDate(2026, 11, 26)));
        QVERIFY(expect(kToday, Qt::Key_PageUp, 0, QDate(2026, 11, 25)));
        QVERIFY(expect(QDate(2026, 11, 25), Qt::Key_PageDown, 0, kToday));
        QVERIFY(expect(kToday, Qt::Key_PageDown, 0, kToday));
        QVERIFY(expect(QDate(2026, 12, 3), Qt::Key_T, 0, kToday));
        QVERIFY(expect(QDate(2026, 12, 3), Qt::Key_Escape, 0, QDate(2026, 12, 3)));
        QVERIFY(expect(QDate(2026, 12, 3), Qt::Key_Return, 0, QDate(2026, 12, 3)));
        QVERIFY(expect(QDate(2026, 12, 3), Qt::Key_Space, 0, QDate(2026, 12, 3)));
        QVERIFY(!HistoryCalendar::move(kToday, Qt::Key_A, 0, kToday));
    }

    void shiftStopsAtTheCurrentMonth() {
        QCOMPARE(HistoryCalendar::shift(kMonth, 1, kToday), kMonth);
        QCOMPARE(HistoryCalendar::shift(kMonth, -1, kToday), QDate(2026, 11, 1));
        QCOMPARE(HistoryCalendar::shift(QDate(2026, 11, 15), 1, kToday), kMonth);
    }

    void defectSelectedRangeCanBeRestarted() {
        const HistoryRangePick selected{QDate(2026, 12, 1), QDate(2026, 12, 3)};
        const HistoryRangePick next = HistoryCalendar::pick(selected, QDate(2026, 12, 10));
        QCOMPARE(next.start, QDate(2026, 12, 10));
        QVERIFY(!next.end.isValid());
    }

    void statusSaysWhatWasPickedAndWhatComesNext() {
        const QLocale us(QLocale::English, QLocale::UnitedStates);
        const auto status = [&](const HistoryRangePick &pick, const QLocale &locale) {
            return shown(HistoryCalendar::status(pick, kToday, locale));
        };
        QCOMPARE(status({}, us), u"Pick a start day"_s);
        QCOMPARE(status({QDate(2026, 12, 3), {}}, us), u"Dec 3 \u2013 pick an end day"_s);
        QCOMPARE(status(HistoryCalendar::hover(QDate(2026, 12, 7), QDate(2026, 12, 3)), us),
                 u"Dec 7 \u2013 pick an end day"_s);
        const HistoryRangePick done = HistoryCalendar::pick({QDate(2026, 12, 3), {}}, QDate(2026, 12, 7));
        QCOMPARE(status(done, us), u"Dec 3 \u2013 Dec 7"_s);
        const HistoryRangePick selected{QDate(2026, 12, 3), QDate(2026, 12, 7)};
        QCOMPARE(status(selected, us), u"Dec 3 \u2013 7 \u00b7 pick a new start day"_s);
        const QLocale britain(QLocale::English, QLocale::UnitedKingdom);
        QCOMPARE(status(selected, britain), u"3 \u2013 7 Dec \u00b7 pick a new start day"_s);
    }

    void aJustFinishedRangeTakesNoMoreClicks() {
        const HistoryRangePick done = HistoryCalendar::pick({QDate(2026, 12, 3), {}}, QDate(2026, 12, 7));
        const HistoryRangePick after = HistoryCalendar::pick(done, QDate(2026, 12, 10));
        QCOMPARE(after.start, done.start);
        QCOMPARE(after.end, done.end);
    }

    void daysAfterTodayAreNotPickedOrPreviewed() {
        const HistoryRangePick anchored{QDate(2026, 12, 20), {}};
        QVERIFY(!HistoryCalendar::pick(anchored, kToday.addDays(1), kToday).end.isValid());
        QCOMPARE(HistoryCalendar::hover(anchored.start, kToday.addDays(1), kToday).mark, HistoryRangeMark::Set);
    }

    void aPreviewMarksTheDayThatWasNotClicked() {
        const HistoryRangePick preview = HistoryCalendar::hover(QDate(2026, 12, 10), QDate(2026, 12, 12), kToday);
        const HistoryMonthGrid grid = HistoryCalendar::month(kMonth, kToday, preview);
        QVERIFY(cellOn(grid, QDate(2026, 12, 11))->preview);
        QVERIFY(cellOn(grid, QDate(2026, 12, 12))->tentative);
        QVERIFY(!cellOn(grid, QDate(2026, 12, 10))->tentative);
        QVERIFY(cellOn(grid, kToday)->today);
    }

    void weekdaysStartOnTheLocalesFirstDay() {
        const QLocale us(QLocale::English, QLocale::UnitedStates);
        const QStringList weekdays = HistoryCalendar::month(kMonth, kToday, {}, us).weekdays;
        QCOMPARE(weekdays.size(), 7);
        QCOMPARE(weekdays.first(), us.standaloneDayName(7, QLocale::NarrowFormat));
    }

    void keysStartFromThePickWhenNoDayHasFocus() {
        const HistoryRangePick selected{QDate(2026, 12, 3), QDate(2026, 12, 7)};
        QCOMPARE(HistoryCalendar::move({}, Qt::Key_Left, 0, kToday, selected), QDate(2026, 12, 6));
        QCOMPARE(HistoryCalendar::move({}, Qt::Key_Left, 0, kToday), kToday.addDays(-1));
    }
};

QTEST_GUILESS_MAIN(HistoryCalendarTests)
#include "history_calendar_tests.moc"
