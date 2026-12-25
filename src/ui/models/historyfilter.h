#pragma once

#include "ui/models/historytake.h"

#include <QDate>
#include <QString>

#include <optional>

// Which takes match a query, app, kind and time window, and that window's title.
namespace kivi::ui {

enum class HistoryWindow {
    AllTime,
    Today,
    Yesterday,
    Last7Days,
    Last30Days,
    Last90Days,
    Custom,
};

struct HistorySpan {
    QDate start;
    QDate end;
};

class HistoryFilter {
public:
    HistoryFilter(QDate today, QString query = {}, QString appKey = {},
                  std::optional<HistoryKind> kind = std::nullopt,
                  HistoryWindow window = HistoryWindow::AllTime, HistorySpan span = {});

    bool matches(const HistoryTake &take) const;
    QString title() const;

private:
    QDate m_today;
    QString m_query;
    QString m_appKey;
    std::optional<HistoryKind> m_kind;
    HistoryWindow m_window = HistoryWindow::AllTime;
    HistorySpan m_span;
};

} // namespace kivi::ui
