#pragma once

#include "core/types.h"

#include <QDate>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace kivi::ui {

struct HistoryDayCell {
    QDate day;
    int column = 0;
    bool inMonth = false;
    bool today = false;
    bool future = false;
    bool rangeStart = false;
    bool rangeEnd = false;
    bool inRange = false;
    bool preview = false;   // the range only follows the pointer or the keys
    bool tentative = false; // the end of a preview that was not clicked
};

struct HistoryMonthGrid {
    QDate month;
    QVector<HistoryDayCell> cells;
    QStringList weekdays;
    bool canGoForward = false;
    QString title;
};

// Set is what is chosen: nothing, one anchor, or the range the list is filtered by.
// Committed is a range just finished here, which takes no more clicks.
enum class HistoryRangeMark { Set, Preview, Committed };

struct HistoryRangePick {
    QDate start;
    QDate end;
    HistoryRangeMark mark = HistoryRangeMark::Set;
    QDate anchor = {}; // of a preview
};

// The month grid and the range a click or a key builds. Titles come from dates.
class HistoryCalendar {
public:
    static HistoryMonthGrid month(QDate month, QDate today, const HistoryRangePick &range = {},
                                  const QLocale &locale = QLocale());
    static HistoryRangePick pick(const HistoryRangePick &current, QDate day, QDate today = {});
    static HistoryRangePick hover(QDate anchor, QDate day, QDate today = {});
    // The line above the grid that says what has been picked and what comes next.
    static Message status(const HistoryRangePick &pick, QDate today, const QLocale &locale = QLocale());
    // key is Qt::Key. modifiers is Qt::KeyboardModifiers. Empty when the key is not the calendar's.
    // Without a focused day, pick says where to start from.
    static std::optional<QDate> move(QDate focus, int key, int modifiers, QDate today,
                                     const HistoryRangePick &pick = {});
    static QDate shift(QDate month, int months, QDate today);
};

} // namespace kivi::ui
