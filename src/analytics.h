#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <QtGlobal>

namespace Kivi {

// Pure local analytics rollup helpers, ported from Kivi's reference
// AnalyticsRollup. Nothing here owns state, touches the network, reads the
// clock, or depends on HistoryStore/QObject, so callers can feed any history
// source and tests can pin the day window explicitly.
//
// Rollup semantics:
//   * Only successful dictations count. Takes in edit mode, failed/cancelled
//     takes, and takes carrying an error are ignored for every statistic.
//   * Word counts split the formatted text on any Unicode whitespace, falling
//     back to raw text when formatted text is empty/whitespace.
//   * The day buckets and headline totals cover the 30-day window ending on
//     `today` (oldest bucket first, today last). Top apps cover all successful
//     dictations in the supplied list, matching the reference's Across Apps
//     section.
//   * Speech duration comes from durationMs (clamped at zero). Words per minute
//     is derived from real duration and is 0 when duration or word count is 0.
//   * The charts unlock once 5 successful dictations exist in the supplied
//     list. unlockRemaining counts down to that threshold.

inline constexpr int kAnalyticsWindowDays = 30;
inline constexpr int kAnalyticsUnlockCaptures = 5;
inline constexpr int kAnalyticsTopAppCount = 6;

// Generic input record mirroring the daemon's take history row. createdAt is
// expected in local time or with an explicit offset (UTC rows are converted to
// local time before choosing a day bucket). id/appClass are carried through for
// callers but do not affect the rollup.
struct AnalyticsTake {
    QString id;
    QString formattedText;
    QString rawText;
    QDateTime createdAt;
    qint64 durationMs = 0;
    QString mode = QStringLiteral("dictate");
    QString status = QStringLiteral("complete");
    QString appName;
    QString appClass;
    QString error;
};

struct AnalyticsDayBucket {
    QDate date;
    QString label; // lowercase invariant-culture "MMM d", e.g. "dec 24"
    int words = 0;
    int dictations = 0;
    qint64 spokenMs = 0;
    double spokenSeconds = 0.0;
    int wordsPerMinute = 0;
};

struct AnalyticsTopApp {
    QString name;
    int words = 0;
    int dictations = 0;
    QString color; // stable palette color derived from the app name
};

struct AnalyticsSummary {
    // 30-day window totals (reference scorecard).
    int totalWords = 0;
    int dictations = 0;
    qint64 spokenMs = 0;
    double spokenSeconds = 0.0;
    int wordsPerMinute = 0;

    // All successful dictations in the supplied list (used by unlock gating).
    int allTimeWords = 0;
    int allTimeDictations = 0;
    qint64 allTimeSpokenMs = 0;

    // 30 buckets ending on `today`, oldest first.
    QVector<AnalyticsDayBucket> days;
    // Up to kAnalyticsTopAppCount entries, ranked by words then app name.
    QVector<AnalyticsTopApp> topApps;

    int unlockThreshold = kAnalyticsUnlockCaptures;
    int unlockRemaining = kAnalyticsUnlockCaptures;
    bool chartsUnlocked = false;
};

// Number of whitespace-separated tokens in `text`; 0 for null/blank text.
int analyticsWordCount(const QString &text);

// Counts words in formattedText, falling back to rawText when formattedText is
// empty or whitespace-only.
int analyticsTakeWordCount(const AnalyticsTake &take);

// Stable palette color for an app name (FNV-1a over lowercase UTF-16 units).
QString analyticsAppColor(const QString &app);

// Builds an AnalyticsTake from a history row (snake_case keys as returned by
// HistoryStore::list, with camelCase fallbacks). Missing mode/status default to
// "dictate"/"complete"; createdAt accepts ISO strings (with milliseconds or
// plain ISO) or a QDateTime.
AnalyticsTake analyticsTakeFromVariantMap(const QVariantMap &row);
QVector<AnalyticsTake> analyticsTakesFromVariantList(const QVariantList &rows);

// 30 day buckets ending on `today` (oldest first). Returns an empty list when
// `today` is invalid. Takes outside the window, invalid timestamps, and takes
// excluded by the rollup rules do not contribute.
QVector<AnalyticsDayBucket> buildAnalyticsDayBuckets(const QVector<AnalyticsTake> &takes,
                                                     const QDate &today);

// Top apps across all successful dictations in `takes`, sorted by word count
// descending then app name case-insensitively. Blank app names group under
// "unknown".
QVector<AnalyticsTopApp> buildAnalyticsTopApps(const QVector<AnalyticsTake> &takes,
                                               int topN = kAnalyticsTopAppCount);

// Computes the full rollup for `today` (local calendar date). Deterministic
// aside from the caller-supplied `today`.
AnalyticsSummary analyticsSummary(const QVector<AnalyticsTake> &takes, const QDate &today);

// QVariant/JSON-friendly conversions for QML, IPC, or tests.
QVariantMap analyticsSummaryToVariantMap(const AnalyticsSummary &summary);
QVariantList analyticsDayBucketsToVariantList(const QVector<AnalyticsDayBucket> &days);
QVariantList analyticsTopAppsToVariantList(const QVector<AnalyticsTopApp> &apps);

} // namespace Kivi
