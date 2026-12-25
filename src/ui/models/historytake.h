#pragma once
#include <QDateTime>
#include <QString>
#include <optional>

namespace kivi::ui {

enum class HistoryKind { Dictation, Edit, HeyKivi };
enum class HistoryStatus { Done, Failed, Unfinished };
enum class HistoryCapture { Unknown, Complete, Retried, Suspect, AudioPending };

struct HistoryTake {
    QString id;
    QString appName;
    QString appKey;
    HistoryKind kind = HistoryKind::Dictation;
    HistoryStatus status = HistoryStatus::Done;
    HistoryCapture capture = HistoryCapture::Unknown;
    QString rawText;
    QString formattedText;
    QDateTime createdAt;
    bool hasRetainedAudio = false;
    bool incompleteAudio = false;
    bool partialRecording = false;
    bool audioIncomplete = false;
    bool canRetry = false;
    std::optional<QString> conversationCopyText;
    std::optional<QString> conversationStatusText;
    QString conversationAsk;
    QString conversationTitle;
    bool retried = false;
};

} // namespace kivi::ui
