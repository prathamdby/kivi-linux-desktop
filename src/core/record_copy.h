#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

namespace Kivi {

// Windows RecordCopy / TakeRetryCopy / RecordRetrySummary strings. English is
// fixed; times use h:mm tt with a narrow no-break space, and counts use en-IN
// grouping, both as RecordCopy.cs does.

constexpr int kRecordCopiedAckMs = 1400;

enum class RecordRetryStage {
    None,
    Retrying,
    RetryingAutomatically,
    Waiting,
};

struct RecordUsage {
    bool loaded = false;
    bool allowed = true;
    QString reason;
    bool hasWeeklyRemaining = false;
    qint64 weeklyRemaining = 0;
    bool hasWordsRemaining = false;
    qint64 wordsRemaining = 0;
};

struct RecordFailedTakeCopy {
    bool canRetry = false;
    QString formattedText;
    QString rawText;
    bool partialRecording = false;
    bool incompleteAudio = false;
    QString audioDescription;
};

struct RecordRetryRow {
    QString title;
    QString line;
};

QString recordOfflineHint();

// Null when the callout stays hidden.
QString recordLimitText(const RecordUsage &usage);

RecordRetryRow recordRetryRow(const RecordFailedTakeCopy &take, RecordRetryStage stage, bool stillFailed,
                              bool offline);
QString recordRetryChip(RecordRetryStage stage);

QString recordRetrySummaryTitle(int count);
QString recordRetrySummaryLine(bool offline);
QString recordRetryMoreTitle(int count);
QString recordRetryToggleTitle(bool open, int count);

QString recordRetryAllProgress(int completed, int total);
QString recordRetryAllTooltip(int count);
QString recordRetryAllSummary(int sent, int still);

QString recordHistoryStatus(RecordRetryStage stage);
QString recordHistoryLine(bool canRetry, bool stillFailed);

QString recordPreview(const QString &text);
QString recordNumber(qint64 value);
QString recordPlural(qint64 value, const QString &one, const QString &many);
QString recordTime(const QDateTime &local);
QString recordDayTitle(const QDate &day, const QDate &now);
QString recordRowTime(const QDateTime &local, const QDateTime &now);
QString recordRowTimeTip(const QDateTime &local, const QDateTime &now);

// Null when there is nothing to put on the clipboard.
QString recordCopyText(const QString &displayText);
QString recordSavedText(const QString &formattedText, const QString &rawText);

} // namespace Kivi
