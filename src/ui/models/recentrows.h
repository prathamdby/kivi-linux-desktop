#pragma once

#include "core/types.h"
#include "ui/models/recentlayout.h"
#include "ui/models/retrycopy.h"

#include <QDateTime>
#include <QString>
#include <QVariantMap>

namespace kivi::ui {

// The small mark on the app icon.
enum class RecentMark { None, Edit, HeyKivi, Failed };

struct RecentRowLook {
    QString id;
    QString captureId; // opens this take in History; empty opens the list
    RecentKind kind = RecentKind::Finished;
    RecentMark mark = RecentMark::None;
    QString text;
    QString ask;      // a conversation's question, quoted, drawn after the text
    QString copyText; // null: nothing to copy
    QString time;
    QString timeTip;
    QString app;
    QString appId; // for the app icon
    Message title;
    Message line;
    Message badge;
    Message badgeTip;
    bool muted = false;
    bool toRetry = false;
    bool showsRetry = false;
    bool showsClear = false;
};

// How one row looks: finished, conversation, or unfinished. Times come from dates, names from appnames,
// retry sentences from RetryCopy.
class RecentRows {
public:
    static RecentRowLook look(const RecentItem &item, const QDateTime &nowLocal, RetryStage stage, bool stillFailed,
                              bool offline, bool retryingAll = false);
};

QVariantMap recentRowMap(const RecentRowLook &look);

} // namespace kivi::ui
