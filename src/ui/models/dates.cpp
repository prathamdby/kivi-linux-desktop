#include "ui/models/dates.h"

#include "ui/models/text.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

QString sentence(const char *source) {
    return shown(Message{source, {}, {}});
}

// Record dates are en-IN whatever the person's locale is.
QString recordFormat(const QDate &day, const QString &pattern) {
    return QLocale(QLocale::English, QLocale::India).toString(day, pattern);
}

QString longDate(const QDate &date, bool withYear, const QLocale &locale) {
    const QString pattern = monthFirst(locale) ? (withYear ? u"MMMM d, yyyy"_s : u"MMMM d"_s)
                                               : (withYear ? u"d MMMM yyyy"_s : u"d MMMM"_s);
    return locale.toString(date, pattern);
}

QString shortDate(const QDate &date, bool withYear, const QLocale &locale) {
    const QString pattern = monthFirst(locale) ? (withYear ? u"MMM d, yyyy"_s : u"MMM d"_s)
                                               : (withYear ? u"d MMM yyyy"_s : u"d MMM"_s);
    return locale.toString(date, pattern);
}

int pastQuote(const QString &pattern, int i) {
    if (i + 1 < pattern.size() && pattern[i + 1] == u'\'')
        return i + 2;
    ++i;
    while (i < pattern.size()) {
        if (pattern[i] == u'\'' && i + 1 < pattern.size() && pattern[i + 1] == u'\'') {
            i += 2;
            continue;
        }
        if (pattern[i] == u'\'')
            return i + 1;
        ++i;
    }
    return i;
}

} // namespace

bool monthFirst(const QLocale &locale) {
    const QString pattern = locale.dateFormat(QLocale::LongFormat);
    int month = -1;
    int day = -1;
    for (int i = 0; i < pattern.size();) {
        if (pattern[i] == u'\'') {
            i = pastQuote(pattern, i);
            continue;
        }
        if (pattern[i] == u'M') {
            if (month < 0)
                month = i;
            ++i;
            continue;
        }
        if (pattern[i] == u'd') {
            int run = 1;
            while (i + run < pattern.size() && pattern[i + run] == u'd')
                ++run;
            if (run != 3 && run != 4 && day < 0)
                day = i;
            i += run;
            continue;
        }
        ++i;
    }
    if (month < 0)
        return false;
    if (day < 0)
        return true;
    return month < day;
}

QString clock(const QTime &time) {
    int hour = time.hour() % 12;
    if (hour == 0)
        hour = 12;
    const QString minute = u"%1"_s.arg(time.minute(), 2, 10, u'0');
    const char *half = time.hour() < 12 ? QT_TRANSLATE_NOOP("Kivi", "AM") : QT_TRANSLATE_NOOP("Kivi", "PM");
    return u"%1:%2\u202f%3"_s.arg(hour).arg(minute).arg(sentence(half));
}

QString dayTitle(const QDate &date, const QDate &today, const QLocale &locale) {
    if (date == today)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Today"));
    if (date == today.addDays(-1))
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Yesterday"));
    if (date >= today.addDays(-6) && date < today)
        return locale.dayName(date.dayOfWeek(), QLocale::LongFormat);
    return longDate(date, date.year() != today.year(), locale);
}

QString rangeTitle(const QDate &start, const QDate &end, const QDate &today, const QLocale &locale) {
    const bool withYear = start.year() != today.year() || end.year() != today.year();
    if (start == end)
        return shortDate(start, withYear, locale);
    if (!withYear && start.year() == end.year() && start.month() == end.month()) {
        if (monthFirst(locale))
            return shortDate(start, false, locale) + u" \u2013 "_s + QString::number(end.day());
        return QString::number(start.day()) + u" \u2013 "_s + shortDate(end, false, locale);
    }
    return shortDate(start, withYear, locale) + u" \u2013 "_s + shortDate(end, withYear, locale);
}

QString recordDay(const QDate &day, const QDate &today) {
    if (day == today)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Today"));
    if (day == today.addDays(-1))
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Yesterday"));
    if (day >= today.addDays(-6) && day < today)
        return recordFormat(day, u"dddd"_s);
    return recordFormat(day, day.year() == today.year() ? u"d MMMM"_s : u"d MMMM yyyy"_s);
}

QString recordRowTime(const QDateTime &local, const QDateTime &now) {
    const QDate day = local.date();
    const QDate today = now.date();
    if (day == today)
        return clock(local.time());
    if (day > today)
        return recordFormat(day, u"d MMM"_s);
    return recordDay(day, today);
}

QString recordRowTimeTip(const QDateTime &local, const QDateTime &now) {
    if (local.date() == now.date())
        return {};
    return recordRowTime(local, now) + u", "_s + clock(local.time());
}

} // namespace kivi::ui
