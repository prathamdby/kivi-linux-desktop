#include "ui/models/historyrows.h"

#include "ui/models/dates.h"
#include "ui/models/text.h"

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kRowCharacters = 720;
constexpr int kLongText = 5760;
constexpr int kLongCut = 1440;

QString clipped(const QString &text) {
    QString working = text.size() > kLongText ? text.left(kLongCut) : text;
    working.replace(u"\r\n"_s, u"\n"_s);
    working.replace(u'\r', u'\n');
    working = working.trimmed();
    if (working.size() > kRowCharacters) {
        QString cut = working.left(kRowCharacters);
        const auto last = std::max(cut.lastIndexOf(u' '), cut.lastIndexOf(u'\n'));
        if (last > 0)
            cut = cut.left(last);
        working = cut + u"\u2026"_s;
    }
    while (working.contains(u"\n\n\n"_s))
        working.replace(u"\n\n\n"_s, u"\n\n"_s);
    return working;
}

HistoryBadge badgeOf(const HistoryTake &take) {
    if (failed(take) || unfinished(take))
        return HistoryBadge::Failed;
    if (take.kind == HistoryKind::HeyKivi)
        return HistoryBadge::HeyKivi;
    if (take.kind == HistoryKind::Edit)
        return HistoryBadge::Edit;
    return HistoryBadge::None;
}

Message badgeHelp(HistoryBadge badge, const QString &app) {
    switch (badge) {
    case HistoryBadge::HeyKivi:
        return {QT_TRANSLATE_NOOP("Kivi", "%1 \u00b7 Hey Kivi"), {app}, {}};
    case HistoryBadge::Edit:
        return {QT_TRANSLATE_NOOP("Kivi", "%1 \u00b7 Voice edit"), {app}, {}};
    case HistoryBadge::Failed:
        return {QT_TRANSLATE_NOOP("Kivi", "%1 \u00b7 Couldn\u2019t finish"), {app}, {}};
    case HistoryBadge::None:
        break;
    }
    return Message::text(app);
}

// App, time, whether it was retried, then what the row says.
QString accessibleName(const HistoryRow &row) {
    QStringList parts{row.appLabel, row.timeLabel};
    if (row.retried)
        parts.append(shown(Message{QT_TRANSLATE_NOOP("Kivi", "retried"), {}, {}}));
    parts.append(row.failedLine.isEmpty() ? row.rowText.section(u'\n', 0, 0) : shown(row.failedLine));
    parts.removeAll(QString());
    return parts.join(u", "_s);
}

} // namespace

HistoryRows::HistoryRows(const QDate &today, HistorySearch search) : m_today(today), m_search(std::move(search)) {}

Message HistoryRows::kindTitle(HistoryKind kind) {
    if (kind == HistoryKind::Edit)
        return {QT_TRANSLATE_NOOP("Kivi", "Voice edit"), {}, {}};
    if (kind == HistoryKind::HeyKivi)
        return {QT_TRANSLATE_NOOP("Kivi", "Hey Kivi"), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Dictation"), {}, {}};
}

Message HistoryRows::pagerTitle(bool newer) {
    if (newer)
        return {QT_TRANSLATE_NOOP("Kivi", "Show newer"), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Show more"), {}, {}};
}

Message HistoryRows::pageError() {
    return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t load more takes."), {}, {}};
}

Message HistoryRows::copyError() {
    return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t copy. Try again."), {}, {}};
}

Message HistoryRows::deleteNotice(bool conversation) {
    if (conversation)
        return {QT_TRANSLATE_NOOP("Kivi", "Conversation deleted"), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Take deleted"), {}, {}};
}

Message HistoryRows::deleteError(bool conversation) {
    if (conversation)
        return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t delete this conversation. Try again."), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t delete this take. Try again."), {}, {}};
}

HistoryRow HistoryRows::row(const HistoryTake &take, RetryStage retry, bool stillFailed) const {
    HistoryRow view;
    const QDateTime local = take.createdAt.toLocalTime();
    view.id = take.id;
    view.dayTitle = dayTitle(local.date(), m_today);
    view.timeLabel = clock(local.time());
    view.appLabel = appLabel(take);
    view.letterText = shortened(view.appLabel, 1).toUpper();
    view.failed = failed(take);
    view.conversation = isConversation(take);
    view.retried = !view.conversation && take.retried;
    view.muted = view.conversation && !take.conversationCopyText;
    const QString body = fullText(take);
    view.rowText = clipped(body);
    view.marks = m_search.marks(view.rowText);
    view.quotedAsk = quotedAsk(take);
    view.badge = badgeOf(take);
    view.badgeHelp = badgeHelp(view.badge, view.appLabel);

    const bool retrying = retry != RetryStage::None;
    const bool offersLine = view.failed || (unfinished(take) && (take.canRetry || retrying));
    if (offersLine)
        view.failedLine = retrying ? RetryCopy::historyRowRetrying()
                                   : RetryCopy::historyLine(retryFacts(take, stillFailed));
    view.showsRetry = offersLine && take.canRetry && !retrying;

    if (!view.failed && !view.muted)
        view.copyText = body;
    if (!view.failed && hasOriginal(take))
        view.originalText = take.rawText;
    view.accessibleName = accessibleName(view);
    return view;
}

QVariantMap historyRowMap(const HistoryRow &row) {
    QVariantList marks;
    for (const HistoryMark &mark : row.marks)
        marks.append(QVariantMap{{u"start"_s, mark.start}, {u"length"_s, mark.length}});
    return {{u"id"_s, row.id},
            {u"dayTitle"_s, row.dayTitle},
            {u"timeLabel"_s, row.timeLabel},
            {u"appLabel"_s, row.appLabel},
            {u"letterText"_s, row.letterText},
            {u"rowText"_s, row.rowText},
            {u"quotedAsk"_s, row.quotedAsk},
            {u"marks"_s, marks},
            {u"badge"_s, static_cast<int>(row.badge)},
            {u"badgeHelp"_s, shown(row.badgeHelp)},
            {u"failedLine"_s, shown(row.failedLine)},
            {u"failed"_s, row.failed},
            {u"conversation"_s, row.conversation},
            {u"retried"_s, row.retried},
            {u"showsRetry"_s, row.showsRetry},
            {u"muted"_s, row.muted},
            {u"copyText"_s, row.copyText},
            {u"originalText"_s, row.originalText},
            {u"accessibleName"_s, row.accessibleName}};
}

} // namespace kivi::ui
