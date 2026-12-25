#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <optional>

namespace Kivi {

struct RecordHistoryTake {
    QString text;
    QString rawText;
    QString appName;
    QString exePath;
    QDateTime timestampUtc;
    QString clientTakeId;
    QString localCaptureId;
    QString status;
    QString captureMode = QStringLiteral("dictate");
    double durationSeconds = 0.0;

    QString displayText() const;
};

struct RecordFailedTake {
    QString key;
    QString captureId;
    QString takeId;
    QDateTime createdAt;
    QString rawText;
    QString formattedText;
    QString appName;
    QString exePath;
    QString status;
    bool canRetry = false;
    bool isPartialRecording = false;
    bool hasIncompleteAudio = false;
    QString audioDescription;

    QString effectiveKey() const;
};

struct RecordConversation {
    QString id;
    QString conversationId;
    QString conversationTitle;
    QString conversationCopyText;
    QString conversationAsk;
    QString conversationStatusText;
    QString conversationKind = QStringLiteral("HeyKivi");
    QString rawText;
    QString formattedText;
    QString appBundleId;
    QString appName;
    QString exePath;
    QString mode;
    QString status;
    QDateTime createdAt;
};

struct RecordHomeConversations {
    QVector<RecordConversation> recent;
    QVector<QDateTime> turns;
    QVector<QDateTime> editTurns;
    QSet<QString> openings;
    bool usedEdit = false;
    bool usedHey = false;

    static RecordHomeConversations none();
};

enum class TakeRetryStage { None, RetryingAutomatically, Waiting, Retrying };

struct RecordRecoveredActivity {
    QString takeId;
    QString captureId;
    QDateTime retriedAt;
};

struct RecordShellUsage {
    bool loaded = false;
    bool allowed = true;
    bool hasWeeklyRemaining = false;
    qint64 weeklyRemaining = 0;
    bool hasWordsRemaining = false;
    qint64 wordsRemaining = 0;
    QString reason;
};

struct RecordCopy {
    static QString offlineHint();
    static QString limitText(const RecordShellUsage &usage);
    static QString number(qint64 n);
    static QString plural(qint64 n, const QString &one, const QString &many);
    static QString preview(const QString &text);
    static QString time(const QDateTime &local);
    static QString dayTitle(const QDateTime &day, const QDateTime &now);
    static QString rowTime(const QDateTime &local, const QDateTime &now);
    static QString rowTimeTip(const QDateTime &local, const QDateTime &now);
    static QString appLabel(const QString &exePath, const QString &appName);
    static QString savedText(const RecordFailedTake &take);
    static QString copyText(const RecordHistoryTake &take);
    static QString copyText(const RecordConversation &conversation);
    static QString appDisplayName(const QString &identity, const QString &suppliedName);
    static QString appFallbackName(const QString &identity);
    static QString collapseWhitespace(const QString &text);
    static QString firstTextElementUpper(const QString &text);
};

struct TakeRetryCopy {
    struct RowText {
        QString title;
        QString line;
    };

    static RowText recordRow(const RecordFailedTake &take, TakeRetryStage stage, bool stillFailed, bool offline);
    static QString chip(TakeRetryStage stage);
    static QString retryAllProgress(int completed, int total);
    static QString retryAllTooltip(int count);
    static QString retryAllSummary(int sent, int still);
    static QString offlineBadge();
    static QString offlineBadgeTooltip();
};

struct RecordRetrySummary {
    static QString title(int count);
    static QString line(bool offline);
    static QString moreTitle(int count);
    static QString toggleTitle(bool open, int count);
};

enum class RecordRecentKind { Finished, Conversation, Unfinished };

struct RecordRecentRow {
    RecordRecentKind kind = RecordRecentKind::Finished;
    QString id;
    QDateTime whenUtc;
    bool isToRetry = false;
    RecordHistoryTake take;
    RecordConversation conversation;
    RecordFailedTake failed;

    QString captureId() const;
};

struct RecordRecentLayout {
    QVector<RecordRecentRow> toRetry;
    QVector<RecordRecentRow> rows;
    // Every CanRetry take. The 2-day window applies only to toRetry.
    QVector<RecordFailedTake> retryAll;
};

struct RecordRecent {
    static constexpr int RecentRows = 4;
    static constexpr int RetryRowsShown = 20;
    static constexpr int RetryWindowDays = 2;
    static constexpr int ClockSlackMinutes = 5;

    static bool isUnfinishedStatus(const QString &status);
    static bool isAhead(const QDateTime &utc, const QDateTime &nowUtc);
    static bool newer(const QDateTime &a, const QDateTime &b, const QDateTime &nowUtc);
    static QHash<QString, QDateTime> pinsOf(const QVector<RecordRecoveredActivity> &activity);
    static RecordRecentLayout layout(const QVector<RecordHistoryTake> &recent,
                                     const QVector<RecordFailedTake> &failed,
                                     const QHash<QString, QDateTime> &pins,
                                     int limit,
                                     const QDateTime &nowUtc,
                                     const QDateTime &retryableSince = QDateTime(),
                                     const QVector<RecordConversation> &conversations = {});
    static QVector<RecordHistoryTake> withoutOpenings(const QVector<RecordHistoryTake> &takes,
                                                      const QSet<QString> &openings);
    static int retryAllCount(const QVector<RecordFailedTake> &failed,
                             const QHash<QString, TakeRetryStage> &stages = {});
    static QVariantList rowViews(const QVector<RecordRecentRow> &rows,
                                 const QDateTime &nowLocal,
                                 bool offline,
                                 const QHash<QString, TakeRetryStage> &stages = {},
                                 const QSet<QString> &stillFailed = {});
    static QVariantMap view(const RecordRecentLayout &layout,
                            const QDateTime &nowLocal,
                            bool offline,
                            const QHash<QString, TakeRetryStage> &stages = {},
                            const QSet<QString> &stillFailed = {},
                            int retryAllCountValue = -1);

    // RecordPage.xaml.cs HandleKey. Text-box focus is the page's guard.
    // selectedHasCopyText is false when the selected row has nothing to copy.
    struct KeyDecision {
        bool handled = false;
        bool selectionChanged = false;
        QString selectedId;
        bool copy = false;
        bool open = false;
    };
    static KeyDecision handleKey(int key,
                                 Qt::KeyboardModifiers modifiers,
                                 const QStringList &shownIds,
                                 const QString &selectedId,
                                 bool selectedHasCopyText);
};

} // namespace Kivi
