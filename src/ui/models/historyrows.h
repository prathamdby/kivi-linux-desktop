#pragma once

#include "core/types.h"
#include "ui/models/historysearch.h"
#include "ui/models/historytake.h"
#include "ui/models/retrycopy.h"

#include <QDate>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

enum class HistoryBadge { None, Failed, Edit, HeyKivi };

struct HistoryRow {
    QString id;
    QString dayTitle;
    QString timeLabel;
    QString appLabel;
    QString letterText;
    QString rowText;
    QString quotedAsk;
    QVector<HistoryMark> marks; // search matches in rowText
    HistoryBadge badge = HistoryBadge::None;
    Message badgeHelp;
    Message failedLine;
    bool failed = false;
    bool conversation = false;
    bool retried = false;
    bool showsRetry = false;
    bool muted = false;
    QString copyText;     // empty when the row offers no copy
    QString originalText; // empty when the row offers no copy of the original
    QString accessibleName;
};

// How one take looks in the list, and what the list says about it. Retry sentences come from RetryCopy.
class HistoryRows {
public:
    explicit HistoryRows(const QDate &today, HistorySearch search = HistorySearch(QString()));

    static Message kindTitle(HistoryKind kind);
    static Message pagerTitle(bool newer);
    static Message pageError();
    static Message copyError();
    static Message deleteNotice(bool conversation);
    static Message deleteError(bool conversation);

    HistoryRow row(const HistoryTake &take, RetryStage retry = RetryStage::None, bool stillFailed = false) const;

private:
    QDate m_today;
    HistorySearch m_search;
};

QVariantMap historyRowMap(const HistoryRow &row);

} // namespace kivi::ui
