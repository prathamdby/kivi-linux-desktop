#pragma once

#include <QDate>
#include <QDateTime>
#include <QLocale>
#include <QString>
#include <QTime>

namespace kivi::ui {

// The month comes first when the first M in QLocale::dateFormat(LongFormat) stands
// before the first d that is not part of ddd or dddd.
bool monthFirst(const QLocale &locale = QLocale());

// "9:05 AM", with U+202F between the minutes and the day period.
QString clock(const QTime &time);

// History only. Today, Yesterday, or the person's long date. Month and day follow monthFirst.
QString dayTitle(const QDate &date, const QDate &today, const QLocale &locale = QLocale());
QString rangeTitle(const QDate &start, const QDate &end, const QDate &today, const QLocale &locale = QLocale());

// Record only. Always day first, en-IN month names, whatever the person's locale is.
QString recordDay(const QDate &day, const QDate &today);
QString recordRowTime(const QDateTime &local, const QDateTime &now);
QString recordRowTimeTip(const QDateTime &local, const QDateTime &now);

} // namespace kivi::ui
