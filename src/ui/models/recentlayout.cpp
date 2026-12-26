#include "ui/models/recentlayout.h"

#include "ui/models/appnames.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

QString finishedId(const RecentFinished &take) {
    if (!take.id.isEmpty())
        return u"take:"_s + take.id;
    if (!take.captureId.isEmpty())
        return u"take:"_s + take.captureId;
    return u"take:"_s + QString::number(take.atUtc.toMSecsSinceEpoch());
}

RecentItem itemOf(const RecentFinished &take, const QHash<QString, QDateTime> &pins) {
    RecentItem item;
    item.kind = RecentKind::Finished;
    item.id = finishedId(take);
    item.atUtc = pins.value(take.id, pins.value(take.captureId, take.atUtc));
    item.finished = take;
    return item;
}

RecentItem itemOf(const RecentUnfinished &take, bool toRetry) {
    RecentItem item;
    item.kind = RecentKind::Unfinished;
    item.id = u"failed:"_s + (take.captureId.isEmpty() ? take.id : take.captureId);
    item.atUtc = take.atUtc;
    item.toRetry = toRetry;
    item.unfinished = take;
    return item;
}

RecentItem itemOf(const RecentConversation &conversation) {
    RecentItem item;
    item.kind = RecentKind::Conversation;
    item.id = u"conversation:"_s + conversation.id;
    item.atUtc = conversation.atUtc;
    item.conversation = conversation;
    return item;
}

// The finished takes that no failed take or conversation already stands for.
QVector<RecentItem> listed(const QVector<RecentFinished> &finished, const QVector<RecentUnfinished> &unfinished,
                           const QSet<QString> &openings, const QHash<QString, QDateTime> &pins) {
    QSet<QString> failedTakes;
    QSet<QString> failedCaptures;
    for (const RecentUnfinished &take : unfinished) {
        if (!take.id.isEmpty())
            failedTakes.insert(take.id);
        if (!take.captureId.isEmpty())
            failedCaptures.insert(take.captureId);
    }
    QVector<RecentItem> items;
    for (const RecentFinished &take : finished) {
        if (RecentLayout::unfinishedStatus(take.status) || failedTakes.contains(take.id)
            || failedCaptures.contains(take.captureId) || openings.contains(take.captureId))
            continue;
        items.append(itemOf(take, pins));
    }
    return items;
}

// A time further ahead than the clocks may differ is taken for wrong and sorts last.
void newestFirst(QVector<RecentItem> &items, const QDateTime &nowUtc) {
    const QDateTime latest = nowUtc.addSecs(RecentLayout::clockSlackMinutes * 60);
    std::stable_sort(items.begin(), items.end(), [&latest](const RecentItem &a, const RecentItem &b) {
        const bool aAhead = a.atUtc > latest;
        const bool bAhead = b.atUtc > latest;
        return aAhead == bAhead ? a.atUtc > b.atUtc : bAhead;
    });
}

} // namespace

bool RecentLayout::unfinishedStatus(const QString &status) {
    return status == "rawOnly"_L1 || status == "recovered"_L1 || status == "audioPending"_L1;
}

QHash<QString, QDateTime> RecentLayout::pins(const QVector<RecentRetried> &retried) {
    QHash<QString, QDateTime> pins;
    for (const RecentRetried &take : retried) {
        if (!take.takeId.isEmpty())
            pins.insert(take.takeId, take.atUtc);
        if (!take.captureId.isEmpty())
            pins.insert(take.captureId, take.atUtc);
    }
    return pins;
}

RecentLayout::Board RecentLayout::layout(const QVector<RecentFinished> &finished,
                                         const QVector<RecentUnfinished> &unfinished,
                                         const Conversations &conversations, const QHash<QString, QDateTime> &pins,
                                         const QDateTime &nowUtc, int limit) {
    Board board;
    QVector<RecentItem> rows = listed(finished, unfinished, conversations.openings, pins);
    for (const RecentConversation &conversation : conversations.recent)
        rows.append(itemOf(conversation));
    const QDateTime since = nowUtc.addDays(-retryWindowDays);
    for (const RecentUnfinished &take : unfinished) {
        if (!take.canRetry) {
            rows.append(itemOf(take, false));
            continue;
        }
        board.retryAll.append(take);
        if (take.atUtc >= since)
            board.toRetry.append(itemOf(take, true));
    }
    newestFirst(board.toRetry, nowUtc);
    newestFirst(rows, nowUtc);
    board.rows = rows.mid(0, qMax(0, limit));
    return board;
}

int RecentLayout::retryAllCount(const QVector<RecentUnfinished> &unfinished, const QSet<QString> &alreadyRetrying) {
    return int(std::count_if(unfinished.cbegin(), unfinished.cend(), [&](const RecentUnfinished &take) {
        return take.canRetry && !alreadyRetrying.contains(take.id);
    }));
}

bool hasResult(const RecentFinished &take) {
    return !RecentLayout::unfinishedStatus(take.status) && !take.words().trimmed().isEmpty();
}

bool sameDay(const QDateTime &atUtc, const QDateTime &nowLocal) {
    return atUtc.toLocalTime().date() == nowLocal.toLocalTime().date();
}

QString takeApp(const QString &saved, const QString &id) {
    if (saved.trimmed().isEmpty() && id.trimmed().isEmpty())
        return {};
    return appName({saved, {}, id});
}

} // namespace kivi::ui
