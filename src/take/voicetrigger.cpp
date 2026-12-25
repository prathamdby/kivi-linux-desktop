#include "take/voicetrigger.h"

#include <QChar>

namespace Kivi {

namespace {

bool isTrailingNoise(const QChar ch) {
    return ch.isSpace() || ch.isPunct();
}

QString trimTrailingNoise(const QString &text) {
    qsizetype end = text.size();
    while (end > 0 && isTrailingNoise(text.at(end - 1)))
        --end;
    return text.left(end);
}

QString foldForMatch(const QString &text) {
    return collapseWhitespace(text.normalized(QString::NormalizationForm_C).toCaseFolded());
}

QString trimPayloadSeparators(const QString &text) {
    qsizetype end = text.size();
    while (end > 0 && text.at(end - 1).isSpace())
        --end;
    while (end > 0) {
        const QChar ch = text.at(end - 1);
        if (ch != QLatin1Char(',') && ch != QLatin1Char(';') && ch != QLatin1Char(':'))
            break;
        --end;
        while (end > 0 && text.at(end - 1).isSpace())
            --end;
    }
    return text.left(end).trimmed();
}

} // namespace

VoiceSendMatch stripVoiceSendTrigger(const QString &text, const QString &trigger) {
    VoiceSendMatch result;
    const QString phrase = normalizeVoiceSendTrigger(trigger);
    const QString phraseFolded = foldForMatch(phrase);
    if (phraseFolded.isEmpty())
        return result;

    const QString clean = trimTrailingNoise(text);
    for (qsizetype i = 0; i <= clean.size(); ++i) {
        if (i > 0 && !clean.at(i - 1).isSpace())
            continue;
        if (foldForMatch(clean.mid(i)) != phraseFolded)
            continue;
        result.matched = true;
        result.text = trimPayloadSeparators(clean.left(i));
        return result;
    }
    return result;
}

bool shouldStopForVoiceSend(const QString &partial, const QString &trigger, bool eligible, bool autoStop) {
    return eligible && autoStop && stripVoiceSendTrigger(partial, trigger).matched;
}

bool voiceSendEligible(const VoiceSendSettings &settings, const VoiceSendTarget &target,
                       const VoiceSendContext &context) {
    if (!settings.enabled || !settings.autoPaste)
        return false;
    if (!target.valid || !target.hasAddress || !target.hasPid || !target.hasTitle || !target.hasClass)
        return false;
    if (target.self || target.sensitive)
        return false;
    if (target.sensitiveUnverified && !settings.allowUnverifiedFocus)
        return false;
    if (context.editMode || context.retry || context.unsafe)
        return false;
    return true;
}

VoiceSendDecision resolveVoiceSendFinal(const QString &formatted, const QString &trigger,
                                        bool eligible, bool pressEnter, bool allowTerminals,
                                        bool targetTerminal, bool pending) {
    VoiceSendDecision decision;
    decision.text = formatted;
    if (!eligible) {
        decision.warning = pending;
        return decision;
    }
    if (formatted.trimmed().isEmpty()) {
        decision.warning = pending;
        return decision;
    }

    const VoiceSendMatch match = stripVoiceSendTrigger(formatted, trigger);
    if (!match.matched) {
        decision.warning = pending;
        return decision;
    }

    decision.matched = true;
    decision.text = match.text;
    decision.submit = pressEnter;
    if (pressEnter && targetTerminal && !allowTerminals) {
        decision.submit = false;
        decision.terminalWithheld = true;
        decision.warning = true;
    }
    if (match.text.trimmed().isEmpty() && !decision.submit) {
        decision.emptyNoEnter = true;
        decision.warning = true;
    }
    return decision;
}

} // namespace Kivi
