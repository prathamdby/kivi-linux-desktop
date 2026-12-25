#pragma once

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <functional>

namespace Kivi {

constexpr int kHistoryPageSize = 50;
constexpr int kHistoryShellWindow = 200;
constexpr int kHistoryMaxLoadedRows = 2000;
constexpr int kHistorySearchCandidateCap = 2000;
constexpr int kHistoryMaxSearchTerms = 16;
constexpr int kHistoryMaxSearchChars = 512;
constexpr int kHistorySearchDebounceMs = 150;
constexpr int kHistoryReloadDebounceMs = 200;
constexpr int kHistoryRowCharacters = 720;
constexpr int kHistoryCopyFeedbackMs = 1600;
constexpr int kHistoryUndoWindowMs = 5000;
constexpr int kHistoryDetailPaneWidth = 540;

enum class HistoryTimeFilter {
    AllTime,
    Today,
    Yesterday,
    Last7Days,
    Last30Days,
    Last90Days,
    Custom,
};

struct HistoryDateRange {
    QDate start;
    QDate end;
    bool isValid() const { return start.isValid() && end.isValid() && start <= end; }
};

struct HistoryFilter {
    QString query;
    QStringList appKeys;
    QStringList kinds;
    HistoryTimeFilter time = HistoryTimeFilter::AllTime;
    HistoryDateRange customRange;
    bool isActive() const;
};

struct HistoryTake {
    QString id;
    QString appName;
    QString appBundleId;
    QString mode;
    QString status;
    QString rawText;
    QString formattedText;
    QDateTime createdAt;
    bool hasRetainedAudio = false;
    bool incompleteAudio = false;
    bool canRetry = false;
    bool isConversation = false;
    QString conversationKind;
    QString conversationStatusText;
    QString conversationCopyText;
    QString conversationAsk;
    QString conversationTitle;
};

struct HistoryRowState {
    bool retrying = false;
    bool retryFailed = false;
    bool exportOnly = false;
};

struct HistoryRowView {
    QString id;
    QString kind;
    QString appLabel;
    QString letterText;
    QString timeLabel;
    QString dayTitle;
    QDate dayKey;
    QString badgeKind;
    QString badgeLabel;
    QString badgeHelp;
    bool retried = false;
    QString rowText;
    QString displayText;
    QString text;
    bool offersCopy = false;
    QString copyText;
    QString failedMessage;
    bool showsFailedLine = false;
    bool showsRetryButton = false;
    bool isFailed = false;
    bool isUnfinished = false;
    bool hasOriginal = false;
    QString originalNote;
    bool isConversation = false;
    bool conversationMuted = false;
    QString quotedAsk;
    QString automationName;
    QString copyError;
};

struct HistoryAppFacet {
    QString key;
    QString label;
    int count = 0;
};

struct HistoryFacets {
    QVector<HistoryAppFacet> apps;
    QHash<QString, int> kindCounts;
};

struct HistoryEmptyStateView {
    QString kind;
    QString title;
    QString subtitle;
    QString body;
    QString primaryLabel;
    bool showsGlyph = false;
    bool showsClear = false;
    bool showsRetry = false;
    bool isFirstRun = false;
    bool isMessage = true;
};

struct HistoryDetailSize {
    double size = 20.0;
    double line = 29.0;
};

struct HistoryDetailView {
    QString id;
    QString kind;
    QString appLabel;
    QString letterText;
    QString metadataLine;
    QString dayTitle;
    QString timeLabel;
    bool retried = false;
    bool isConversation = false;
    bool isMuted = false;
    QString quotedAsk;
    QString replyText;
    QString outcomeText;
    bool isFailed = false;
    bool isUnfinished = false;
    bool hasText = false;
    bool hasOriginal = false;
    QString originalNote;
    bool showOriginal = false;
    int modeIndex = 1;
    QString formattedText;
    QString rawText;
    QString displayText;
    QString copyTextShown;
    double textSize = 23.0;
    double textLineHeight = 32.0;
    QString failureTitle;
    QString failureMessage;
    bool retryAvailable = false;
    bool retryInFlight = false;
    bool retryStillFailed = false;
    QString retryStatus;
    QString retryProgress;
    bool hasRetryProgress = false;
    QString inlineNote;
    bool downloadAvailable = false;
    QString downloadLabel = QStringLiteral("Download audio");
    QString downloadDescription = QStringLiteral("Save the kept recording as a WAV file");
    bool reportAvailable = false;
    bool copyOriginalAvailable = false;
};

HistoryTake historyTakeFromJson(const QJsonObject &object, bool isConversation = false);
QVector<HistoryTake> historyTakesFromJson(const QJsonArray &array, bool conversations = false);

QString historyDayTitle(const QDate &dayLocal, const QDate &nowLocal);
QString historyTimeLabel(const QDateTime &local);
QString historyMetadataLine(const QDateTime &createdUtc, const QDate &nowLocal);
QString historyMakeRowText(const QString &text);
QString historyAppLabel(const HistoryTake &take);
QString historyAppKey(const HistoryTake &take);
QString historyTakeKind(const HistoryTake &take);
QString historyKindTitle(const QString &kind);
HistoryRowView historyRowView(const HistoryTake &take, const QDate &nowLocal,
                              const HistoryRowState &state = HistoryRowState{});
QString historyFailedMessage(const HistoryTake &take, const HistoryRowState &state);
QString historyRowAutomationName(const HistoryRowView &row);
QString historyCopyErrorText();

QString historyTruncateQuery(const QString &query);
QStringList historySearchWords(const QString &query);
QString historyFold(const QString &value);
bool historyTakeMatchesTerms(const HistoryTake &take, const QStringList &terms);
QStringList historyHighlightTerms(const QString &query);

QDateTime historyRangeStartUtc(const HistoryTimeFilter &filter, const QDate &nowLocalLocal,
                               const HistoryDateRange &range, bool *hasInterval = nullptr);
QDateTime historyRangeEndUtc(const HistoryTimeFilter &filter, const QDate &nowLocal,
                             const HistoryDateRange &range, bool *hasInterval = nullptr);
bool historyTakeMatchesFilter(const HistoryTake &take, const HistoryFilter &filter, const QDate &nowLocal);
QVector<HistoryTake> historyFilterTakes(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                        const QDate &nowLocal);
HistoryFacets historyFilterFacets(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                  const QDate &nowLocal);
QString historyTimeFilterTitle(HistoryTimeFilter filter, const HistoryDateRange &range = HistoryDateRange{},
                               const QDate &nowLocal = QDate::currentDate());
QString historyRangeTitle(const QDate &start, const QDate &end, const QDate &nowLocal);
QStringList historyTimePresetTitles();

HistoryEmptyStateView historyEmptyState(const QString &kind, const QString &query, bool filtered,
                                        const QString &chord = QString());
HistoryEmptyStateView historyEmptyStateFor(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                           const QDate &nowLocal, bool loadFailed,
                                           const QString &chord = QString());

QString historyPagerTitle(bool newer);
int historyResolvedOffset(int total, int fetchLimit, int page, int windowOffset, bool isRollingWindow);
int historyEarlierOffset(int currentOffset, int total, int windowSize, int pageSize);
int historyNewerOffset(int currentOffset, int pageSize);
bool historyCanLoadEarlier(int offset, int visibleCount, int total);
bool historyCanLoadNewer(int offset);

HistoryDetailView historyDetailView(const HistoryTake &take, const QDate &nowLocal, bool showOriginal = false);
HistoryDetailView historyDetailWithOriginal(const HistoryDetailView &base, bool showOriginal);
HistoryDetailSize historyDetailSizeFor(const QString &text);
QString historyDetailFailureTitle(const HistoryTake &take, bool retryStillFailed);
QString historyDetailFailureMessage(const HistoryTake &take, bool retryAvailable, bool retryInFlight,
                                    bool retryStillFailed, bool exportOnly);
bool historyDetailHasOriginal(const HistoryTake &take);
QString historyDetailOriginalNote(const HistoryTake &take);
QString historyDetailDownloadLabel(const HistoryTake &take);
QString historyDetailDownloadDescription(const HistoryTake &take);
QString historyDownloadDialogTitle(const HistoryTake &take);
QString historySuggestedWavName(const HistoryTake &take);
QString historyDownloadMessage(int outcome);
QString historyDeleteNotice(bool conversation);
QString historyDeleteFailureNotice(bool conversation);
QString historyOpenFailedNote();

class HistoryCopyFeedback {
public:
    bool copy(const QString &text, const std::function<bool(const QString &)> &writer, qint64 nowMs);
    void tick(qint64 nowMs);
    bool justCopied() const { return m_justCopied; }
    bool hasCopyError() const { return m_hasCopyError; }
    QString copyError() const;
    qint64 copiedUntilMs() const { return m_copiedUntil; }
private:
    bool m_justCopied = false;
    bool m_hasCopyError = false;
    qint64 m_copiedUntil = 0;
};

class HistoryListModel {
public:
    void installFirstPage(const QVector<HistoryTake> &takes, int total, int offset = 0);
    bool appendPage(const QVector<HistoryTake> &takes, int total, int offset);
    const QVector<HistoryTake> &takes() const { return m_takes; }
    int total() const { return m_total; }
    int loadedCount() const { return m_takes.size(); }
    int offset() const { return m_offset; }
    bool hasMore() const { return m_offset + m_takes.size() < m_total && m_takes.size() < kHistoryMaxLoadedRows; }
    bool pageError() const { return !m_pageError.isEmpty(); }
    const QString &pageErrorText() const { return m_pageError; }
    void setPageError(const QString &error) { m_pageError = error; }
    void clearPageError() { m_pageError.clear(); }
    void setLoading(bool loading) { m_loading = loading; }
    bool isLoading() const { return m_loading; }
    const HistoryFilter &filter() const { return m_filter; }
    void setFilter(const HistoryFilter &filter) { m_filter = filter; }
    void setQuery(const QString &query) { m_filter.query = historyTruncateQuery(query); }
    QVector<HistoryTake> filteredTakes(const QDate &nowLocal) const;
    QVector<HistoryTake> visibleTakes(const QDate &nowLocal) const;
    HistoryFacets facets(const QDate &nowLocal) const;
    const QString &selectedId() const { return m_selectedId; }
    void select(const QString &id) { m_selectedId = id; }
    bool isPendingDelete(const QString &id) const { return m_pendingDeletes.contains(id); }
    bool pendingDeleteIsConversation(const QString &id) const { return m_pendingConversation.value(id, false); }
    bool canUndo() const { return !m_waiting.isEmpty(); }
    QStringList pendingDeleteIds() const { return m_pendingDeletes; }
    QStringList waitingDeleteIds() const;
    bool deleteTake(const QString &id, bool moveSelection = true);
    bool undoDelete(const QString &id = QString());
    bool startDeleteCommit(const QString &id);
    QStringList flushPendingDeletes();
    bool finishDelete(const QString &id, bool removedOnServer);
    QString lastDeleteError;
    QString lastDeleteNotice;
private:
    void adjustSelection(const QString &id, const QStringList &before);
    QVector<HistoryTake> m_takes;
    int m_total = 0;
    int m_offset = 0;
    bool m_loading = false;
    QString m_pageError;
    HistoryFilter m_filter;
    QString m_selectedId;
    QStringList m_pendingDeletes;
    QHash<QString, bool> m_pendingConversation;
    QStringList m_waiting;
};

} // namespace Kivi
