#include "ui/models/historyrows.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QTime>

#include <algorithm>

namespace kivi::ui {

namespace {

constexpr int kRowCharacters = 720;
constexpr int kLongText = 5760;
constexpr int kLongCut = 1440;

using namespace Qt::StringLiterals;

QString shown(const char *source) {
    return QCoreApplication::translate("Kivi", source);
}

bool dayComesFirst() {
    const QString pattern = QLocale().dateFormat(QLocale::ShortFormat).trimmed();
    return !pattern.startsWith(u'M');
}

QString clipped(const QString &text) {
    if (text.isEmpty())
        return {};
    QString working = text.size() > kLongText ? text.left(kLongCut) : text;
    working.replace(u"\r\n"_s, u"\n"_s);
    working.replace(u'\r', u'\n');
    working = working.trimmed();
    if (working.size() > kRowCharacters) {
        QString cut = working.left(kRowCharacters);
        const int last = std::max(cut.lastIndexOf(u' '), cut.lastIndexOf(u'\n'));
        if (last > 0)
            cut = cut.left(last);
        working = cut + u"…"_s;
    }
    while (working.contains(u"\n\n\n"_s))
        working.replace(u"\n\n\n"_s, u"\n\n"_s);
    return working;
}

QString fullText(const HistoryTake &take) {
    if (take.kind == HistoryKind::HeyKivi) {
        if (!take.conversationCopyText.has_value()) {
            if (take.conversationStatusText.has_value())
                return *take.conversationStatusText;
            return shown(QT_TRANSLATE_NOOP("Kivi", "Kivi couldn’t finish this one."));
        }
        return *take.conversationCopyText;
    }
    if (take.formattedText.trimmed().isEmpty())
        return take.rawText;
    return take.formattedText;
}

QString quotedAsk(const HistoryTake &take, const QString &body) {
    if (take.kind != HistoryKind::HeyKivi)
        return {};
    const QString trimmedAsk = take.conversationAsk.trimmed();
    const QString ask = trimmedAsk.isEmpty() ? take.conversationTitle.trimmed() : trimmedAsk;
    if (ask.isEmpty() || ask.simplified() == body.simplified())
        return {};
    QString line = ask;
    line.replace(u'\n', u' ');
    line.replace(u'\r', u' ');
    return u"\u201c%1\u201d"_s.arg(line);
}

bool failed(const HistoryTake &take) {
    if (take.kind == HistoryKind::HeyKivi)
        return false;
    if (take.status == HistoryStatus::Failed || take.capture == HistoryCapture::AudioPending)
        return true;
    return fullText(take).trimmed().isEmpty();
}

bool unfinished(const HistoryTake &take) {
    return take.kind != HistoryKind::HeyKivi && !failed(take) && take.status == HistoryStatus::Unfinished;
}

bool showsFailedLine(const HistoryTake &take) {
    return failed(take) || (unfinished(take) && take.canRetry);
}

QString failedSentence(const HistoryTake &take, HistoryRetry retry) {
    if (retry == HistoryRetry::Running)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Retrying…"));
    if (retry == HistoryRetry::StillFailed)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Still couldn’t finish. Check your internet, then try again."));
    if (!failed(take) || take.canRetry)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Kivi couldn’t finish this take."));
    if (!take.incompleteAudio)
        return shown(QT_TRANSLATE_NOOP(
            "Kivi", "Kivi couldn’t finish this take, and no audio was kept to try again."));
    return shown(QT_TRANSLATE_NOOP(
        "Kivi", "Kivi couldn’t finish this take, and its audio is incomplete, so it can only be exported."));
}

QString dayTitle(const QDate &day, const QDate &today) {
    if (day == today)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Today"));
    if (day == today.addDays(-1))
        return shown(QT_TRANSLATE_NOOP("Kivi", "Yesterday"));
    if (day >= today.addDays(-6) && day < today)
        return QLocale().dayName(day.dayOfWeek(), QLocale::LongFormat);
    const QString month = QLocale().monthName(day.month(), QLocale::LongFormat);
    const bool dayFirst = dayComesFirst();
    QString title = dayFirst ? u"%1 %2"_s.arg(day.day()).arg(month) : u"%1 %2"_s.arg(month).arg(day.day());
    if (day.year() == today.year())
        return title;
    const QString year = dayFirst ? u" %1"_s : u", %1"_s;
    return title + year.arg(day.year());
}

QString timeLabel(const QTime &time) {
    int hour = time.hour() % 12;
    if (hour == 0)
        hour = 12;
    const QString minute = u"%1"_s.arg(time.minute(), 2, 10, u'0');
    const char *half = time.hour() < 12 ? QT_TRANSLATE_NOOP("Kivi", "AM") : QT_TRANSLATE_NOOP("Kivi", "PM");
    return u"%1:%2\u202f%3"_s.arg(hour).arg(minute).arg(shown(half));
}

HistoryBadge badgeFor(const HistoryTake &take) {
    if (failed(take) || unfinished(take))
        return HistoryBadge::Failed;
    if (take.kind == HistoryKind::HeyKivi)
        return HistoryBadge::HeyKivi;
    if (take.kind == HistoryKind::Edit)
        return HistoryBadge::Edit;
    return HistoryBadge::None;
}

QString helpFor(HistoryBadge badge, const QString &app) {
    if (badge == HistoryBadge::HeyKivi)
        return app + u" · "_s + HistoryRows::kindTitle(HistoryKind::HeyKivi);
    if (badge == HistoryBadge::Edit)
        return app + u" · "_s + HistoryRows::kindTitle(HistoryKind::Edit);
    if (badge == HistoryBadge::Failed)
        return app + u" · "_s + shown(QT_TRANSLATE_NOOP("Kivi", "Couldn’t finish"));
    return app;
}

} // namespace

HistoryRows::HistoryRows(const QDate &today) : m_today(today) {}

QString HistoryRows::kindTitle(HistoryKind kind) {
    if (kind == HistoryKind::Edit)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Voice edit"));
    if (kind == HistoryKind::HeyKivi)
        return shown(QT_TRANSLATE_NOOP("Kivi", "Hey Kivi"));
    return shown(QT_TRANSLATE_NOOP("Kivi", "Dictation"));
}

HistoryRow HistoryRows::row(const HistoryTake &take, HistoryRetry retry) const {
    HistoryRow view;
    const QDateTime local = take.createdAt.toLocalTime();
    view.dayTitle = dayTitle(local.date(), m_today);
    view.timeLabel = timeLabel(local.time());
    const QString name = take.appName.trimmed();
    view.appLabel = name.isEmpty() ? shown(QT_TRANSLATE_NOOP("Kivi", "Unknown app")) : name;
    const QString body = fullText(take);
    view.rowText = clipped(body);
    view.quotedAsk = quotedAsk(take, body);
    view.muted = take.kind == HistoryKind::HeyKivi && !take.conversationCopyText.has_value();
    view.badge = badgeFor(take);
    view.badgeHelp = helpFor(view.badge, view.appLabel);
    const bool visible = showsFailedLine(take) || retry != HistoryRetry::Idle;
    view.failedLine = visible ? failedSentence(take, retry) : QString();
    view.showsRetry = showsFailedLine(take) && take.canRetry && retry != HistoryRetry::Running;
    return view;
}

} // namespace kivi::ui
