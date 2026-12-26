#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

namespace kivi::ui {

enum class RecentKind { Finished, Conversation, Unfinished };
enum class RecentMode { Dictate, Edit, DictateEdit };
enum class ConversationKind { HeyKivi, Edit };

struct RecentFinished {
    QString id;
    QString captureId;
    RecentMode mode = RecentMode::Dictate;
    QString status;
    QString text;
    QString rawText;
    QString appName;
    QString appId;
    QDateTime atUtc;
    double durationSeconds = 0;

    // The formatted words, or the raw ones when there are none.
    QString words() const { return text.trimmed().isEmpty() ? rawText : text; }
};

struct RecentUnfinished {
    QString id;
    QString captureId;
    QDateTime atUtc;
    QString rawText;
    QString formattedText;
    QString appName;
    QString appId;
    QString status;
    bool canRetry = false;
    bool partialRecording = false;
    bool incompleteAudio = false;
    QString audioDescription;
};

// A null QString is absent; an empty one was saved empty.
struct RecentConversation {
    QString id;
    ConversationKind kind = ConversationKind::HeyKivi;
    QString title;
    QString ask;
    QString copyText;
    QString statusText;
    QString appName;
    QString appId;
    QDateTime atUtc;
};

// The newest conversations, and what today's counts need from all of them.
struct Conversations {
    QVector<RecentConversation> recent;
    QVector<QDateTime> turnsUtc;     // every answered turn
    QVector<QDateTime> editTurnsUtc; // those of voice-edit conversations
    QSet<QString> openings;          // captures that opened one; their take rows are hidden
    bool usedEdit = false;
    bool usedHey = false;
};

// A take that was retried and now counts as recently active.
struct RecentRetried {
    QString takeId;
    QString captureId;
    QDateTime atUtc;
};

struct RecentItem {
    RecentKind kind = RecentKind::Finished;
    QString id;
    QDateTime atUtc;
    bool toRetry = false;
    RecentFinished finished;
    RecentConversation conversation;
    RecentUnfinished unfinished;
};

// Which takes to show, their order, the retry group, and retry all.
// retryAll is every canRetry take. The two-day window applies only to the retry group.
class RecentLayout {
public:
    static constexpr int recentRows = 4;
    static constexpr int retryRowsShown = 20;
    static constexpr int retryWindowDays = 2;
    static constexpr int clockSlackMinutes = 5;

    struct Board {
        QVector<RecentItem> toRetry;
        QVector<RecentItem> rows;
        QVector<RecentUnfinished> retryAll;

        QVector<RecentItem> retryRows() const { return toRetry.mid(0, retryRowsShown); }
        int retriesInHistory() const { return qMax(0, int(toRetry.size()) - retryRowsShown); }
    };

    static bool unfinishedStatus(const QString &status);
    // By take id and by capture id, the time each was retried.
    static QHash<QString, QDateTime> pins(const QVector<RecentRetried> &retried);
    static Board layout(const QVector<RecentFinished> &finished, const QVector<RecentUnfinished> &unfinished,
                        const Conversations &conversations, const QHash<QString, QDateTime> &pins,
                        const QDateTime &nowUtc, int limit = recentRows);
    // alreadyRetrying holds take ids.
    static int retryAllCount(const QVector<RecentUnfinished> &unfinished, const QSet<QString> &alreadyRetrying = {});
};

// Whether a take came to an end with words in it.
bool hasResult(const RecentFinished &take);
bool sameDay(const QDateTime &atUtc, const QDateTime &nowLocal);
// appName(), but empty when a take names no app at all.
QString takeApp(const QString &saved, const QString &id);

} // namespace kivi::ui
