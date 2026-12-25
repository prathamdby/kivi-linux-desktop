#pragma once

#include "core/types.h"

#include <QString>

namespace kivi::ui {

enum class RetryStage { None, RetryingAutomatically, Waiting, Retrying };

// What a retry sentence needs. History and Record both pass this; neither owns the sentences.
struct RetryFacts {
    bool canRetry = false;
    bool stillFailed = false;
    bool offline = false;
    bool partialRecording = false;
    bool incompleteAudio = false;
    QString audioDescription;
    QString savedText;
};

struct RetryRowText {
    Message title;
    Message line;
};

class RetryCopy {
public:
    static RetryRowText recordRow(const RetryFacts &facts, RetryStage stage);
    static Message chip(RetryStage stage);
    static Message retryAllProgress(int completed, int total);
    static Message retryAllTooltip(int count);
    static Message retryAllSummary(int sent, int still);
    static Message offlineBadge();
    static Message offlineBadgeTooltip();
    static Message summaryTitle(int count);
    static Message summaryLine(bool offline);
    static Message moreTitle(int count);
    static Message toggleTitle(bool open, int count);
    static Message historyStatus(const RetryFacts &facts, RetryStage stage);
    static Message historyLine(const RetryFacts &facts);
    static Message historyRowRetrying();
    // What is left of a recording that was cut short.
    static Message audioDescription(bool partialRecording, bool onlyBeginning);

private:
    RetryCopy() = delete;
};

} // namespace kivi::ui
