#include "ui/models/historydetail.h"

#include "ui/models/dates.h"
#include "ui/models/text.h"

#include <QUuid>

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kShortText = 140;
constexpr int kLongText = 420;

QString whenOf(const QDateTime &created, const QDate &today) {
    const QDateTime local = created.toLocalTime();
    return dayTitle(local.date(), today) + u", "_s + clock(local.time());
}

Message failureMessage(const HistoryTake &take, bool retryable, bool stillFailed) {
    if (retryable && stillFailed) {
        return {QT_TRANSLATE_NOOP("Kivi", "Kivi still can\u2019t reach the server. Check your internet, then try again. "
                                          "Your audio is safe on this PC."),
                {},
                {}};
    }
    if (retryable) {
        return {QT_TRANSLATE_NOOP("Kivi", "The network dropped before Kivi finished. Your audio is saved on this PC, "
                                          "so you can try again."),
                {},
                {}};
    }
    if (take.incompleteAudio) {
        return {QT_TRANSLATE_NOOP("Kivi", "Your audio is on this PC but is incomplete, so it can only be downloaded."),
                {},
                {}};
    }
    if (take.capture == HistoryCapture::Complete || take.capture == HistoryCapture::Retried
        || take.capture == HistoryCapture::Suspect) {
        return {QT_TRANSLATE_NOOP("Kivi", "No words came through in this take, and no audio was kept to try again."),
                {},
                {}};
    }
    return {QT_TRANSLATE_NOOP("Kivi", "The connection dropped before any audio reached Kivi, so there is nothing to "
                                      "try again with."),
            {},
            {}};
}

// Longer words are set smaller.
void sizeText(HistoryPane &view, const QString &text) {
    if (text.size() > kLongText) {
        view.textSize = 18.0;
        view.textLineHeight = 28.0;
    } else if (text.size() > kShortText) {
        view.textSize = 20.0;
        view.textLineHeight = 29.0;
    }
}

void fillConversation(HistoryPane &view, const HistoryTake &take) {
    view.displayText = fullText(take);
    if (view.muted) {
        view.outcomeText = missingReply(take);
    } else {
        view.replyText = view.displayText;
        view.copyText = view.displayText;
    }
    view.hasText = !view.muted;
    view.textSize = 20.0;
    view.textLineHeight = 29.0;
}

void fillWords(HistoryPane &view, const HistoryTake &take, bool showOriginal) {
    const QString words = fullText(take);
    view.hasOriginal = hasOriginal(take);
    if (view.hasOriginal) {
        view.originalText = take.rawText;
    } else {
        view.originalNote = take.rawText.trimmed().isEmpty()
                                ? Message{QT_TRANSLATE_NOOP("Kivi", "Original not saved"), {}, {}}
                                : Message{QT_TRANSLATE_NOOP("Kivi", "No changes"), {}, {}};
    }
    view.displayText = showOriginal && view.hasOriginal ? take.rawText : words;
    view.hasText = view.state != HistoryPaneState::Failed;
    if (view.hasText)
        view.copyText = view.displayText;
    sizeText(view, words);
}

void fillRetry(HistoryPane &view, const HistoryTake &take, RetryStage stage, bool stillFailed) {
    const bool retrying = stage != RetryStage::None;
    const bool still = stillFailed && !retrying;
    const bool retryable = take.canRetry || retrying;
    if (retrying)
        view.retryProgress = RetryCopy::historyStatus(retryFacts(take, false), stage);
    const bool failedPane = view.state == HistoryPaneState::Failed;
    if (!failedPane && !(view.state == HistoryPaneState::Unfinished && retryable))
        return;
    view.retryAvailable = take.canRetry && !retrying;
    view.failureTitle = still ? Message{QT_TRANSLATE_NOOP("Kivi", "Still couldn\u2019t finish"), {}, {}}
                              : Message{QT_TRANSLATE_NOOP("Kivi", "Kivi couldn\u2019t finish this take"), {}, {}};
    if (failedPane)
        view.failureMessage = failureMessage(take, retryable, still);
}

// The failed pane offers the recording of any take, the menu only that of a dictation.
void fillDownload(HistoryPane &view, const HistoryTake &take) {
    view.downloadAvailable = take.hasRetainedAudio
                             && (view.state == HistoryPaneState::Failed || take.kind == HistoryKind::Dictation);
    view.downloadLabel = take.incompleteAudio
                             ? Message{QT_TRANSLATE_NOOP("Kivi", "Download incomplete audio"), {}, {}}
                             : Message{QT_TRANSLATE_NOOP("Kivi", "Download audio"), {}, {}};
    view.downloadDescription = take.hasRetainedAudio && take.incompleteAudio
                                   ? RetryCopy::audioDescription(take.partialRecording, take.audioIncomplete)
                                   : Message{QT_TRANSLATE_NOOP("Kivi", "Save the kept recording as a WAV file"), {}, {}};
}

} // namespace

HistoryDetail::HistoryDetail(HistoryTake take, QDate today, bool showOriginal, RetryStage retry, bool stillFailed)
    : m_take(std::move(take)), m_today(today), m_showOriginal(showOriginal), m_retry(retry), m_stillFailed(stillFailed) {}

HistoryPane HistoryDetail::pane() const {
    HistoryPane view;
    view.appLabel = appLabel(m_take);
    view.letterText = shortened(view.appLabel, 1).toUpper();
    view.when = whenOf(m_take.createdAt, m_today);
    view.conversation = isConversation(m_take);
    view.quotedAsk = quotedAsk(m_take);
    if (view.conversation) {
        view.muted = !m_take.conversationCopyText;
        fillConversation(view, m_take);
        return view;
    }
    view.retried = m_take.retried;
    if (failed(m_take))
        view.state = HistoryPaneState::Failed;
    else if (unfinished(m_take))
        view.state = HistoryPaneState::Unfinished;
    fillWords(view, m_take, m_showOriginal);
    fillRetry(view, m_take, m_retry, m_stillFailed);
    fillDownload(view, m_take);
    return view;
}

Message HistoryDetail::openError() {
    return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t open this take. Try again."), {}, {}};
}

Message HistoryDetail::saveTitle(const HistoryTake &take) {
    if (take.incompleteAudio)
        return {QT_TRANSLATE_NOOP("Kivi", "Save incomplete Kivi recording"), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Save Kivi recording"), {}, {}};
}

Message HistoryDetail::fileName(const HistoryTake &take) {
    const QUuid id = QUuid::fromString(take.id);
    const QString tag = id.isNull() ? u"audio"_s : id.toString(QUuid::Id128).left(8).toUpper();
    if (take.incompleteAudio)
        return {QT_TRANSLATE_NOOP("Kivi", "Kivi incomplete recording %1.wav"), {tag}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Kivi recording %1.wav"), {tag}, {}};
}

Message HistoryDetail::exportError(HistoryExport result) {
    switch (result) {
    case HistoryExport::Failed:
        return {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t save the recording. Try again."), {}, {}};
    case HistoryExport::Unavailable:
        return {QT_TRANSLATE_NOOP("Kivi", "That recording is no longer on this PC."), {}, {}};
    case HistoryExport::Saved:
        break;
    }
    return {};
}

QVariantMap historyPaneMap(const HistoryPane &pane) {
    return {{u"appLabel"_s, pane.appLabel},
            {u"letterText"_s, pane.letterText},
            {u"when"_s, pane.when},
            {u"retried"_s, pane.retried},
            {u"conversation"_s, pane.conversation},
            {u"muted"_s, pane.muted},
            {u"quotedAsk"_s, pane.quotedAsk},
            {u"replyText"_s, pane.replyText},
            {u"outcomeText"_s, shown(pane.outcomeText)},
            {u"state"_s, static_cast<int>(pane.state)},
            {u"hasText"_s, pane.hasText},
            {u"hasOriginal"_s, pane.hasOriginal},
            {u"originalNote"_s, shown(pane.originalNote)},
            {u"displayText"_s, pane.displayText},
            {u"copyText"_s, pane.copyText},
            {u"originalText"_s, pane.originalText},
            {u"textSize"_s, pane.textSize},
            {u"textLineHeight"_s, pane.textLineHeight},
            {u"failureTitle"_s, shown(pane.failureTitle)},
            {u"failureMessage"_s, shown(pane.failureMessage)},
            {u"retryProgress"_s, shown(pane.retryProgress)},
            {u"retryAvailable"_s, pane.retryAvailable},
            {u"downloadAvailable"_s, pane.downloadAvailable},
            {u"downloadLabel"_s, shown(pane.downloadLabel)},
            {u"downloadDescription"_s, shown(pane.downloadDescription)}};
}

} // namespace kivi::ui
