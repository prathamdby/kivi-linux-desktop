#include "core/record_copy.h"

#include <algorithm>

namespace Kivi {
namespace {

bool blank(const QString &text) {
    for (const QChar ch : text) {
        if (!ch.isSpace())
            return false;
    }
    return true;
}

QString weekWords() {
    return QStringLiteral("You\u2019ve used this week\u2019s words. They reset on Monday.");
}

QString monthWords() {
    return QStringLiteral("You\u2019ve used this month\u2019s words. They renew next month.");
}

QString monthAudio() {
    return QStringLiteral("You\u2019ve used this month\u2019s talking time. It renews next month.");
}

QString orgDisabled() {
    return QStringLiteral("Your workspace is turned off. Ask its admin to turn it back on.");
}

QString limitFallback() {
    return QStringLiteral("Kivi can\u2019t take new words right now. Settings \u25b8 Plan says why.");
}

QString englishWeekday(const QDate &day) {
    static const char *names[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    const int index = day.dayOfWeek() - 1;
    if (index < 0 || index > 6)
        return {};
    return QString::fromLatin1(names[index]);
}

QString englishMonth(const QDate &day, bool shortName) {
    static const char *full[] = {"January", "February", "March",     "April",   "May",      "June",
                                 "July",    "August",   "September", "October", "November", "December"};
    static const char *abbr[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const int index = day.month() - 1;
    if (index < 0 || index > 11)
        return {};
    return QString::fromLatin1(shortName ? abbr[index] : full[index]);
}

QString collapsedSaved(const RecordFailedTakeCopy &take) {
    const QString source = blank(take.formattedText) ? take.rawText : take.formattedText;
    if (blank(source))
        return {};
    QString text = source;
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text = text.trimmed();
    if (text.isEmpty())
        return {};
    return text;
}

} // namespace

QString recordOfflineHint() {
    return QStringLiteral("Takes stay on this PC. Retry them when you\u2019re back online.");
}

QString recordLimitText(const RecordUsage &usage) {
    if (!usage.loaded)
        return {};
    if (usage.allowed) {
        const bool weeklyOpen = !usage.hasWeeklyRemaining || usage.weeklyRemaining > 0;
        if (weeklyOpen && (!usage.hasWordsRemaining || usage.wordsRemaining > 0))
            return {};
    }
    if (usage.reason == QLatin1String("weekly_word_limit_exceeded"))
        return weekWords();
    if (usage.reason == QLatin1String("monthly_word_limit_exceeded"))
        return monthWords();
    if (usage.reason == QLatin1String("monthly_audio_limit_exceeded"))
        return monthAudio();
    if (usage.reason == QLatin1String("org_disabled"))
        return orgDisabled();
    if (usage.hasWeeklyRemaining && usage.weeklyRemaining <= 0)
        return weekWords();
    if (usage.hasWordsRemaining && usage.wordsRemaining <= 0)
        return monthWords();
    return limitFallback();
}

RecordRetryRow recordRetryRow(const RecordFailedTakeCopy &take, RecordRetryStage stage, bool stillFailed, bool offline) {
    switch (stage) {
    case RecordRetryStage::RetryingAutomatically:
        return {QStringLiteral("Kivi is trying this take again"),
                QStringLiteral("Retrying once on its own. Sending your recording\u2026")};
    case RecordRetryStage::Waiting:
        return {QStringLiteral("Waiting to retry this take"),
                QStringLiteral("It starts when the take being retried now finishes.")};
    case RecordRetryStage::Retrying:
        return {QStringLiteral("Retrying this take"), QStringLiteral("Sending your recording\u2026")};
    case RecordRetryStage::None:
        break;
    }
    if (stillFailed) {
        if (!offline)
            return {QStringLiteral("Still couldn\u2019t finish this take."), QStringLiteral("Try again in a moment.")};
        return {QStringLiteral("Still couldn\u2019t finish. You\u2019re offline."),
                QStringLiteral("Retry when you\u2019re back online.")};
    }
    const QString saved = collapsedSaved(take);
    const QString title = (take.canRetry || !saved.isNull()) ? QStringLiteral("We couldn\u2019t finish this take.")
                                                             : QStringLiteral("Nothing was recorded in this take.");
    QString line;
    if (!saved.isNull())
        line = recordPreview(saved);
    else if (take.partialRecording || take.incompleteAudio)
        line = recordPreview(take.audioDescription);
    else if (take.canRetry)
        line = QStringLiteral("Your recording is safe on this PC. Retry to get the words.");
    else
        line = QStringLiteral("There\u2019s nothing to try again with.");
    return {title, line};
}

QString recordRetryChip(RecordRetryStage stage) {
    switch (stage) {
    case RecordRetryStage::None:
        return {};
    case RecordRetryStage::Waiting:
        return QStringLiteral("Waiting");
    case RecordRetryStage::Retrying:
    case RecordRetryStage::RetryingAutomatically:
        return QStringLiteral("Retrying");
    }
    return QStringLiteral("Retrying");
}

QString recordRetrySummaryTitle(int count) {
    return recordPlural(count, QStringLiteral("take to retry"), QStringLiteral("takes to retry"));
}

QString recordRetrySummaryLine(bool offline) {
    if (!offline)
        return QStringLiteral("Kivi kept what you said.");
    return QStringLiteral("Retry when you\u2019re back online.");
}

QString recordRetryMoreTitle(int count) {
    return recordNumber(count) + QStringLiteral(" more in History");
}

QString recordRetryToggleTitle(bool open, int count) {
    if (!open)
        return count == 1 ? QStringLiteral("View") : QStringLiteral("View all");
    return QStringLiteral("Hide");
}

QString recordRetryAllProgress(int completed, int total) {
    return QStringLiteral("Retrying %1 of %2").arg(std::min(completed + 1, total)).arg(total);
}

QString recordRetryAllTooltip(int count) {
    if (count == 1)
        return QStringLiteral("1 take to retry");
    return QStringLiteral("%1 takes to retry").arg(count);
}

QString recordRetryAllSummary(int sent, int still) {
    if (still != 0) {
        const QString head = sent == 1 ? QStringLiteral("1 take is") : QStringLiteral("%1 takes are").arg(sent);
        return head + QStringLiteral(" back in Recent. %1 still couldn\u2019t finish.").arg(still);
    }
    if (sent != 1)
        return QStringLiteral("All %1 are back in Recent.").arg(sent);
    return QStringLiteral("It\u2019s back in Recent.");
}

QString recordHistoryStatus(RecordRetryStage stage) {
    switch (stage) {
    case RecordRetryStage::Waiting:
        return QStringLiteral("Waiting to retry. It starts when the take being retried now finishes.");
    case RecordRetryStage::RetryingAutomatically:
        return QStringLiteral("Kivi is trying this again on its own \u00b7 sending your recording\u2026");
    case RecordRetryStage::Retrying:
        return QStringLiteral("Retrying \u00b7 sending your recording\u2026");
    case RecordRetryStage::None:
        break;
    }
    return {};
}

QString recordHistoryLine(bool canRetry, bool stillFailed) {
    if (!stillFailed) {
        if (!canRetry)
            return QStringLiteral("Kivi couldn\u2019t finish this take, and no audio was kept to try again.");
        return QStringLiteral("Kivi couldn\u2019t finish this take.");
    }
    return QStringLiteral("Still couldn\u2019t finish. Check your internet, then try again.");
}

QString recordPreview(const QString &text) {
    QStringList parts;
    QString current;
    const auto flush = [&] {
        if (!current.isEmpty()) {
            parts.append(current);
            current.clear();
        }
    };
    for (const QChar ch : text) {
        if (ch == QLatin1Char(' ') || ch == QLatin1Char('\t') || ch == QLatin1Char('\r') || ch == QLatin1Char('\n')
            || ch == QChar(0x2028) || ch == QChar(0x2029))
            flush();
        else
            current += ch;
    }
    flush();
    return parts.join(QLatin1Char(' '));
}

QString recordNumber(qint64 value) {
    const bool negative = value < 0;
    const quint64 magnitude = negative ? static_cast<quint64>(-(value + 1)) + 1 : static_cast<quint64>(value);
    const QString digits = QString::number(magnitude);
    if (digits.size() <= 3)
        return (negative ? QStringLiteral("-") : QString()) + digits;
    const QString last = digits.right(3);
    QString head = digits.left(digits.size() - 3);
    QString grouped;
    while (head.size() > 2) {
        grouped = QStringLiteral(",") + head.right(2) + grouped;
        head.chop(2);
    }
    return (negative ? QStringLiteral("-") : QString()) + head + grouped + QStringLiteral(",") + last;
}

QString recordPlural(qint64 value, const QString &one, const QString &many) {
    return recordNumber(value) + QLatin1Char(' ') + (value == 1 ? one : many);
}

QString recordTime(const QDateTime &local) {
    const QTime time = local.time();
    int hour = time.hour() % 12;
    if (hour == 0)
        hour = 12;
    const QString minute = QStringLiteral("%1").arg(time.minute(), 2, 10, QLatin1Char('0'));
    const QString suffix = time.hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM");
    return QStringLiteral("%1:%2\u202f%3").arg(hour).arg(minute).arg(suffix);
}

QString recordDayTitle(const QDate &day, const QDate &now) {
    if (!day.isValid() || !now.isValid())
        return {};
    if (day == now)
        return QStringLiteral("Today");
    if (day == now.addDays(-1))
        return QStringLiteral("Yesterday");
    if (day >= now.addDays(-6) && day < now)
        return englishWeekday(day);
    const QString title = QStringLiteral("%1 %2").arg(day.day()).arg(englishMonth(day, false));
    if (day.year() != now.year())
        return title + QStringLiteral(" %1").arg(day.year());
    return title;
}

QString recordRowTime(const QDateTime &local, const QDateTime &now) {
    const QDate day = local.date();
    const QDate today = now.date();
    if (day == today)
        return recordTime(local);
    if (day > today)
        return QStringLiteral("%1 %2").arg(day.day()).arg(englishMonth(day, true));
    return recordDayTitle(day, today);
}

QString recordRowTimeTip(const QDateTime &local, const QDateTime &now) {
    if (local.date() == now.date())
        return {};
    return recordRowTime(local, now) + QStringLiteral(", ") + recordTime(local);
}

QString recordCopyText(const QString &displayText) {
    if (blank(displayText))
        return {};
    return displayText;
}

QString recordSavedText(const QString &formattedText, const QString &rawText) {
    const QString text = blank(formattedText) ? rawText : formattedText;
    if (blank(text))
        return {};
    return text;
}

} // namespace Kivi
