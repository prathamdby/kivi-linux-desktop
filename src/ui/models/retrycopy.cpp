#include "ui/models/retrycopy.h"

#include "ui/models/text.h"

namespace kivi::ui {

namespace {

Message sentence(const char *source, QStringList args = {}) {
    return Message{source, std::move(args), {}};
}

QString savedLine(const QString &saved) {
    if (saved.trimmed().isEmpty())
        return {};
    QString text = saved;
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return text.trimmed();
}

Message retryWhenOnline() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Retry when you\u2019re back online."));
}

Message takesToRetry(int count, const QString &number) {
    if (count == 1)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "1 take to retry"));
    return sentence(QT_TRANSLATE_NOOP("Kivi", "%1 takes to retry"), {number});
}

RetryRowText stillFailedRow(bool offline) {
    if (!offline) {
        return {sentence(QT_TRANSLATE_NOOP("Kivi", "Still couldn\u2019t finish this take.")),
                sentence(QT_TRANSLATE_NOOP("Kivi", "Try again in a moment."))};
    }
    return {sentence(QT_TRANSLATE_NOOP("Kivi", "Still couldn\u2019t finish. You\u2019re offline.")),
            retryWhenOnline()};
}

RetryRowText offeredRow(const RetryFacts &facts) {
    const QString saved = savedLine(facts.savedText);
    const bool hasSaved = !saved.isEmpty();
    const Message title = facts.canRetry || hasSaved
                              ? sentence(QT_TRANSLATE_NOOP("Kivi", "We couldn\u2019t finish this take."))
                              : sentence(QT_TRANSLATE_NOOP("Kivi", "Nothing was recorded in this take."));
    Message line;
    if (hasSaved)
        line = Message::text(saved);
    else if (facts.partialRecording || facts.incompleteAudio)
        line = Message::text(facts.audioDescription);
    else if (facts.canRetry)
        line = sentence(QT_TRANSLATE_NOOP("Kivi", "Your recording is safe on this PC. Retry to get the words."));
    else
        line = sentence(QT_TRANSLATE_NOOP("Kivi", "There\u2019s nothing to try again with."));
    return {title, line};
}

} // namespace

RetryRowText RetryCopy::recordRow(const RetryFacts &facts, RetryStage stage) {
    switch (stage) {
    case RetryStage::RetryingAutomatically:
        return {sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi is trying this take again")),
                sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying once on its own. Sending your recording\u2026"))};
    case RetryStage::Waiting:
        return {sentence(QT_TRANSLATE_NOOP("Kivi", "Waiting to retry this take")),
                sentence(QT_TRANSLATE_NOOP("Kivi", "It starts when the take being retried now finishes."))};
    case RetryStage::Retrying:
        return {sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying this take")),
                sentence(QT_TRANSLATE_NOOP("Kivi", "Sending your recording\u2026"))};
    case RetryStage::None:
        break;
    }
    if (facts.stillFailed)
        return stillFailedRow(facts.offline);
    return offeredRow(facts);
}

Message RetryCopy::chip(RetryStage stage) {
    switch (stage) {
    case RetryStage::None:
        return {};
    case RetryStage::Waiting:
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Waiting"));
    case RetryStage::Retrying:
    case RetryStage::RetryingAutomatically:
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying"));
    }
    return {};
}

Message RetryCopy::retryAllProgress(int completed, int total) {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying %1 of %2"),
                    {QString::number(qMin(completed + 1, total)), QString::number(total)});
}

Message RetryCopy::retryAllTooltip(int count) {
    return takesToRetry(count, QString::number(count));
}

Message RetryCopy::retryAllSummary(int sent, int still) {
    if (still != 0) {
        if (sent == 1) {
            return sentence(QT_TRANSLATE_NOOP("Kivi", "1 take is back in Recent. %1 still couldn\u2019t finish."),
                            {QString::number(still)});
        }
        return sentence(QT_TRANSLATE_NOOP("Kivi", "%1 takes are back in Recent. %2 still couldn\u2019t finish."),
                        {QString::number(sent), QString::number(still)});
    }
    if (sent != 1)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "All %1 are back in Recent."), {QString::number(sent)});
    return sentence(QT_TRANSLATE_NOOP("Kivi", "It\u2019s back in Recent."));
}

Message RetryCopy::offlineBadge() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Offline"));
}

Message RetryCopy::offlineBadgeTooltip() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Takes stay on this PC. Retry them when you\u2019re back online."));
}

Message RetryCopy::summaryTitle(int count) {
    return takesToRetry(count, grouped(count));
}

Message RetryCopy::summaryLine(bool offline) {
    if (offline)
        return retryWhenOnline();
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi kept what you said."));
}

Message RetryCopy::moreTitle(int count) {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "%1 more in History"), {grouped(count)});
}

Message RetryCopy::toggleTitle(bool open, int count) {
    if (open)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Hide"));
    if (count == 1)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "View"));
    return sentence(QT_TRANSLATE_NOOP("Kivi", "View all"));
}

Message RetryCopy::historyStatus(const RetryFacts &facts, RetryStage stage) {
    switch (stage) {
    case RetryStage::Waiting:
        return sentence(QT_TRANSLATE_NOOP("Kivi",
                                          "Waiting to retry. It starts when the take being retried now finishes."));
    case RetryStage::RetryingAutomatically:
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi is trying this again on its own \u00b7 sending your recording\u2026"));
    case RetryStage::Retrying:
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying \u00b7 sending your recording\u2026"));
    case RetryStage::None:
        break;
    }
    if (facts.stillFailed)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Still couldn\u2019t finish. Check your internet, then try again."));
    return {};
}

Message RetryCopy::historyLine(const RetryFacts &facts) {
    if (facts.stillFailed)
        return historyStatus(facts, RetryStage::None);
    if (facts.canRetry)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi couldn\u2019t finish this take."));
    if (facts.incompleteAudio) {
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi", "Kivi couldn\u2019t finish this take, and its audio is incomplete, so it can only be exported."));
    }
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi couldn\u2019t finish this take, and no audio was kept to try again."));
}

Message RetryCopy::historyRowRetrying() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Retrying\u2026"));
}

Message RetryCopy::audioDescription(bool partialRecording, bool onlyBeginning) {
    if (partialRecording) {
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi", "partial recording \u00b7 kivi closed before it finished \u2014 retry sends what was saved"));
    }
    if (onlyBeginning)
        return sentence(QT_TRANSLATE_NOOP("Kivi", "incomplete recording \u00b7 only the saved beginning is available"));
    return sentence(QT_TRANSLATE_NOOP("Kivi", "incomplete recording \u00b7 some audio is missing"));
}

} // namespace kivi::ui
