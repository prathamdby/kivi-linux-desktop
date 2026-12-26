#include "ui/models/historytake.h"

#include "ui/models/appnames.h"
#include "ui/models/text.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

bool hasWords(const HistoryTake &take) {
    return !take.formattedText.trimmed().isEmpty() || !take.rawText.trimmed().isEmpty();
}

} // namespace

bool isConversation(const HistoryTake &take) {
    return take.conversation || take.kind == HistoryKind::HeyKivi;
}

bool failed(const HistoryTake &take) {
    if (isConversation(take))
        return false;
    if (take.status == HistoryStatus::Failed || take.capture == HistoryCapture::AudioPending)
        return true;
    return !hasWords(take);
}

bool unfinished(const HistoryTake &take) {
    return !isConversation(take) && !failed(take) && take.status == HistoryStatus::Unfinished;
}

QString appLabel(const HistoryTake &take) {
    return appName({take.appName, take.installedName, take.appKey});
}

Message missingReply(const HistoryTake &take) {
    if (take.conversationStatusText)
        return Message::text(*take.conversationStatusText);
    return unansweredLine();
}

Message unansweredLine() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Kivi couldn\u2019t finish this one."), {}, {}};
}

QString fullText(const HistoryTake &take) {
    if (isConversation(take))
        return take.conversationCopyText ? *take.conversationCopyText : shown(missingReply(take));
    return take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
}

bool hasOriginal(const HistoryTake &take) {
    const QString raw = take.rawText.trimmed();
    return !isConversation(take) && !raw.isEmpty() && raw != fullText(take).trimmed();
}

QString quotedAsk(const QString &ask, const QString &title, const QString &headed) {
    QString question = (ask.isNull() ? title : ask).trimmed();
    if (question.isEmpty() || collapsed(question) == collapsed(headed))
        return {};
    question.replace(u'\n', u' ');
    question.replace(u'\r', u' ');
    return u"\u201c%1\u201d"_s.arg(question);
}

QString quotedAsk(const HistoryTake &take) {
    if (!isConversation(take))
        return {};
    return quotedAsk(take.conversationAsk, take.conversationTitle, fullText(take));
}

RetryFacts retryFacts(const HistoryTake &take, bool stillFailed) {
    RetryFacts facts;
    facts.canRetry = take.canRetry;
    facts.stillFailed = stillFailed;
    facts.incompleteAudio = take.incompleteAudio;
    facts.partialRecording = take.partialRecording;
    return facts;
}

} // namespace kivi::ui
