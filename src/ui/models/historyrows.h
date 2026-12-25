#pragma once

#include "ui/models/historytake.h"

#include <QDate>
#include <QString>

namespace kivi::ui {

enum class HistoryBadge { None, Failed, Edit, HeyKivi };

// The retry the list is showing on this row, separate from the take's status.
enum class HistoryRetry { Idle, Running, StillFailed };

struct HistoryRow {
    QString dayTitle;
    QString timeLabel;
    QString appLabel;
    QString rowText;
    QString quotedAsk;
    HistoryBadge badge = HistoryBadge::None;
    QString badgeHelp;
    QString failedLine;
    bool showsRetry = false;
    bool muted = false;
};

// How one take looks in the list. It does not filter, page, or open the detail pane.
class HistoryRows {
public:
    explicit HistoryRows(const QDate &today);

    static QString kindTitle(HistoryKind kind);
    HistoryRow row(const HistoryTake &take, HistoryRetry retry = HistoryRetry::Idle) const;

private:
    QDate m_today;
};

} // namespace kivi::ui
