#pragma once

#include "ui/models/historytake.h"

#include "core/types.h"

#include <QDate>
#include <QString>

namespace kivi::ui {

enum class HistoryPaneState { Shown, Failed, Unfinished };

struct HistoryWhen {
    Message day;
    QString dayText;
    QString clock;
    Message meridiem;
};

// Detail pane for one take. Does not filter the list or page it.
struct HistoryPane {
    QString appLabel;
    Message unknownApp;
    QString letterText;
    HistoryWhen when;
    bool retried = false;
    bool conversation = false;
    bool muted = false;
    QString quotedAsk;
    QString replyText;
    Message outcomeText;
    HistoryPaneState state = HistoryPaneState::Shown;
    bool hasText = false;
    bool hasOriginal = false;
    Message originalNote;
    QString displayText;
    QString copyText;
    double textSize = 23.0;
    double textLineHeight = 32.0;
    Message failureTitle;
    Message failureMessage;
    bool downloadAvailable = false;
    Message downloadLabel;
    Message downloadDescription;
};

class HistoryDetail {
public:
    explicit HistoryDetail(HistoryTake take, QDate today, bool showOriginal = false,
                           bool retryStillFailed = false);

    HistoryPane pane() const;

private:
    HistoryTake m_take;
    QDate m_today;
    bool m_showOriginal = false;
    bool m_retryStillFailed = false;
};

} // namespace kivi::ui
