#pragma once

#include "core/types.h"
#include "ui/models/retrycopy.h"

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
    QString installedName;
    HistoryKind kind = HistoryKind::Dictation;
    HistoryStatus status = HistoryStatus::Done;
    HistoryCapture capture = HistoryCapture::Unknown;
    QString rawText;
    QString formattedText;
    QDateTime createdAt;
    bool hasRetainedAudio = false;
    bool incompleteAudio = false; // the kept audio is not the whole take
    bool partialRecording = false;
    bool audioIncomplete = false; // only the beginning was saved
    bool canRetry = false;
    bool conversation = false; // a session with Kivi, which an edit can be too
    std::optional<QString> conversationCopyText;
    std::optional<QString> conversationStatusText;
    QString conversationAsk;
    QString conversationTitle;
    bool retried = false;
};

// A failed take that still has text is failed. The list and the detail pane both use this.
bool failed(const HistoryTake &take);
bool unfinished(const HistoryTake &take);
bool isConversation(const HistoryTake &take);

// The sentence of a session Kivi could not answer, when the service sent none.
Message unansweredLine();
// The question of a session in quotes. The title stands in only for a null ask, and the result is empty
// when it would repeat the text it heads.
QString quotedAsk(const QString &ask, const QString &title, const QString &headed);

QString appLabel(const HistoryTake &take);
// What a conversation shows in place of a reply it does not have.
Message missingReply(const HistoryTake &take);
// The reply of a conversation, else the formatted words, else the raw ones.
QString fullText(const HistoryTake &take);
bool hasOriginal(const HistoryTake &take);
QString quotedAsk(const HistoryTake &take);
RetryFacts retryFacts(const HistoryTake &take, bool stillFailed);

} // namespace kivi::ui
