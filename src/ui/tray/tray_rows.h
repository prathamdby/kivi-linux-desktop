#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// The popover's rows, worked out from snapshots of history, clipboard history
// and recovery. Nothing here keeps state.
//
// Input maps use the keys the service already sends:
//   takes      id, created_at, mode, status, raw_text, formatted_text, app_name
//   clipboard  id, createdAt, text, source
//   recovered  takeId, retriedAt, text, app_name (takes a retry brought back)
//   failed     id, raw_text, formatted_text, app_name, canRetry, and optionally
//              hasSource (there is audio or text to try again with)
//   progress   busy, completed, total, recovered, failed, activeKey, message
// Any take-like map may carry iconSource, a URL of the app's icon.
namespace Kivi::Tray {

struct RecentSources {
    QVariantList takes;
    QVariantList clipboard;
    QVariantList recovered;
    QVariantList failed;
};

// Newest first: at most four rows, or thirty while searching. Each row has key,
// text, preview, app, iconSource and retried.
QVariantList recentRows(const RecentSources &sources, const QString &query);

// The first `limit` failed takes. Each row has key, text, preview, app,
// iconSource, empty, unrecoverable, canRetry and retrying.
QVariantList failedRows(const QVariantList &failed, int limit, const QVariantMap &progress);

int retryableCount(const QVariantList &failed);

// The line beside "retry all", empty when there is nothing to say.
QString recoveryStatus(const QVariantMap &progress, int retryable);

// The controls in the rows that can hold keyboard focus, top to bottom:
// a row's key, "<key>:retry", "<key>:dismiss" and "failed:more".
QStringList focusKeys(const QVariantList &recent, const QVariantList &failed, bool busy, bool showMore);

} // namespace Kivi::Tray
