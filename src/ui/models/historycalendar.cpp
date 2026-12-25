#include "ui/models/historycalendar.h"

#include "ui/models/dates.h"

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

QDate monthStart(const QDate &date) {
    if (!date.isValid())
        return {};
    return QDate(date.year(), date.month(), 1);
}

int columnOf(int dayOfWeek, const QLocale &locale) {
    return (dayOfWeek - static_cast<int>(locale.firstDayOfWeek()) + 7) % 7;
}

QDate notAfter(const QDate &day, const QDate &today) {
    if (today.isValid() && day.isValid() && day > today)
        return today;
    return day;
}

QDate dayIn(const QDate &day, const QDate &month, const QDate &today) {
    const QDate start = monthStart(month);
    const int number = qMin(day.isValid() ? day.day() : 1, start.daysInMonth());
    return notAfter(QDate(start.year(), start.month(), number), today);
}

bool blocked(int modifiers) {
    return (modifiers & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier)) != 0;
}

HistoryRangePick ordered(QDate start, QDate end, HistoryRangeMark mark) {
    if (end < start)
        std::swap(start, end);
    return {start, end, mark, {}};
}

// The day without a year.
QString monthDay(const QDate &date, const QLocale &locale) {
    return rangeTitle(date, date, date, locale);
}

QDate startingDay(const HistoryRangePick &pick, const QDate &today) {
    if (pick.mark == HistoryRangeMark::Preview)
        return pick.anchor;
    if (pick.end.isValid())
        return pick.end;
    return pick.start.isValid() ? pick.start : today;
}

} // namespace

HistoryMonthGrid HistoryCalendar::month(QDate month, QDate today, const HistoryRangePick &range, const QLocale &locale) {
    HistoryMonthGrid grid;
    QDate lo = range.start;
    QDate hi = range.end.isValid() ? range.end : range.start;
    if (hi < lo)
        std::swap(lo, hi);
    const QDate start = monthStart(month.isValid() ? month : hi.isValid() ? hi : today);
    if (!start.isValid())
        return grid;
    grid.month = start;
    grid.canGoForward = today.isValid() && start < monthStart(today);
    grid.title = locale.standaloneMonthName(start.month(), QLocale::LongFormat) + u' ' + QString::number(start.year());
    for (int i = 0; i < 7; ++i) {
        const int dayOfWeek = (static_cast<int>(locale.firstDayOfWeek()) - 1 + i) % 7 + 1;
        grid.weekdays.append(locale.standaloneDayName(dayOfWeek, QLocale::NarrowFormat));
    }

    const bool spanned = lo.isValid() && lo != hi;
    const bool preview = range.mark == HistoryRangeMark::Preview;
    grid.cells.reserve(start.daysInMonth());
    for (int i = 0; i < start.daysInMonth(); ++i) {
        HistoryDayCell cell;
        cell.day = start.addDays(i);
        cell.column = columnOf(cell.day.dayOfWeek(), locale);
        cell.inMonth = true;
        cell.today = cell.day == today;
        cell.future = today.isValid() && cell.day > today;
        cell.rangeStart = cell.day == lo;
        cell.rangeEnd = cell.day == hi;
        cell.inRange = spanned && cell.day >= lo && cell.day <= hi;
        cell.preview = preview && (cell.inRange || cell.rangeStart);
        cell.tentative = preview && (cell.rangeStart || cell.rangeEnd) && cell.day != range.anchor;
        grid.cells.append(cell);
    }
    return grid;
}

HistoryRangePick HistoryCalendar::pick(const HistoryRangePick &current, QDate day, QDate today) {
    if (!day.isValid() || (today.isValid() && day > today) || current.mark == HistoryRangeMark::Committed)
        return current;
    if (current.mark == HistoryRangeMark::Preview)
        return ordered(current.anchor, day, HistoryRangeMark::Committed);
    if (current.start.isValid() && !current.end.isValid())
        return ordered(current.start, day, HistoryRangeMark::Committed);
    return {day, {}, HistoryRangeMark::Set, {}};
}

HistoryRangePick HistoryCalendar::hover(QDate anchor, QDate day, QDate today) {
    if (!anchor.isValid())
        return {};
    if (!day.isValid() || day == anchor || (today.isValid() && day > today))
        return {anchor, {}, HistoryRangeMark::Set, {}};
    HistoryRangePick preview = ordered(anchor, day, HistoryRangeMark::Preview);
    preview.anchor = anchor;
    return preview;
}

Message HistoryCalendar::status(const HistoryRangePick &pick, QDate today, const QLocale &locale) {
    if (!pick.start.isValid())
        return {QT_TRANSLATE_NOOP("Kivi", "Pick a start day"), {}, {}};
    const bool anchored = pick.mark == HistoryRangeMark::Preview || !pick.end.isValid();
    if (anchored) {
        const QDate anchor = pick.mark == HistoryRangeMark::Preview ? pick.anchor : pick.start;
        return {QT_TRANSLATE_NOOP("Kivi", "%1 \u2013 pick an end day"), {monthDay(anchor, locale)}, {}};
    }
    if (pick.mark == HistoryRangeMark::Committed)
        return Message::text(monthDay(pick.start, locale) + u" \u2013 "_s + monthDay(pick.end, locale));
    return {QT_TRANSLATE_NOOP("Kivi", "%1 \u00b7 pick a new start day"),
            {rangeTitle(pick.start, pick.end, today, locale)},
            {}};
}

std::optional<QDate> HistoryCalendar::move(QDate focus, int key, int modifiers, QDate today,
                                           const HistoryRangePick &pick) {
    if (blocked(modifiers))
        return std::nullopt;
    if (!focus.isValid())
        focus = startingDay(pick, today);
    switch (key) {
    case Qt::Key_Left:
        return notAfter(focus.addDays(-1), today);
    case Qt::Key_Right:
        return notAfter(focus.addDays(1), today);
    case Qt::Key_Up:
        return notAfter(focus.addDays(-7), today);
    case Qt::Key_Down:
        return notAfter(focus.addDays(7), today);
    case Qt::Key_PageUp:
        return dayIn(focus, monthStart(focus).addMonths(-1), today);
    case Qt::Key_PageDown: {
        const QDate next = monthStart(focus).addMonths(1);
        if (today.isValid() && next > monthStart(today))
            return focus;
        return dayIn(focus, next, today);
    }
    case Qt::Key_T:
        return today.isValid() ? today : focus;
    case Qt::Key_Escape:
    case Qt::Key_Return:
    case Qt::Key_Space:
        return focus;
    default:
        return std::nullopt;
    }
}

QDate HistoryCalendar::shift(QDate month, int months, QDate today) {
    const QDate start = monthStart(month.isValid() ? month : today);
    if (!start.isValid())
        return {};
    const QDate next = start.addMonths(months);
    if (months > 0 && today.isValid() && next > monthStart(today))
        return start;
    return next;
}

} // namespace kivi::ui
