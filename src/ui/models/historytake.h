#pragma once
#include <QDateTime>
#include <QString>
#include <optional>

namespace kivi::ui {

enum class HistoryKind { Dictation, Edit, HeyKivi };
enum class HistoryStatus { Done, Failed, Unfinished };

struct HistoryTake {
    QString id;
    QString appName;
    QString appKey;
    HistoryKind kind = HistoryKind::Dictation;
    HistoryStatus status = HistoryStatus::Done;
    QString rawText;
    QString formattedText;
    QDateTime createdAt;
    bool hasRetainedAudio = false;
    bool incompleteAudio = false;
    bool canRetry = false;
    std::optional<QString> conversationCopyText;
    QString conversationAsk;
    QString conversationTitle;
    bool retried = false;
};

}
