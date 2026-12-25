#pragma once

#include "core/types.h"
#include "ui/models/historytake.h"
#include "ui/models/retrycopy.h"

#include <QDate>
#include <QString>
#include <QVariantMap>

namespace kivi::ui {

enum class HistoryPaneState { Shown, Failed, Unfinished };

enum class HistoryExport { Saved, Failed, Unavailable };

// Detail pane for one take. Retry sentences come from RetryCopy; this pane does not own a second copy.
struct HistoryPane {
    QString appLabel;
    QString letterText;
    QString when;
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
    QString originalText;
    double textSize = 23.0;
    double textLineHeight = 32.0;
    Message failureTitle;
    Message failureMessage;
    Message retryProgress;
    bool retryAvailable = false;
    bool downloadAvailable = false;
    Message downloadLabel;
    Message downloadDescription;
};

class HistoryDetail {
public:
    explicit HistoryDetail(HistoryTake take, QDate today, bool showOriginal = false,
                           RetryStage retry = RetryStage::None, bool stillFailed = false);

    HistoryPane pane() const;

    static Message openError();
    // For saving a take's kept recording.
    static Message saveTitle(const HistoryTake &take);
    static Message fileName(const HistoryTake &take);
    // Empty when the recording was saved.
    static Message exportError(HistoryExport result);

private:
    HistoryTake m_take;
    QDate m_today;
    bool m_showOriginal = false;
    RetryStage m_retry = RetryStage::None;
    bool m_stillFailed = false;
};

QVariantMap historyPaneMap(const HistoryPane &pane);

} // namespace kivi::ui
