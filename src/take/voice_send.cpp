#include "take/voice_send.h"

#include "core/trigger.h"
#include "store/settings.h"

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

QStringView withoutTrailingNoise(QStringView text) {
    while (!text.isEmpty() && (text.back().isSpace() || text.back().isPunct()))
        text.chop(1);
    return text;
}

QString withoutTrailingSeparators(QStringView text) {
    while (!text.isEmpty() && (text.back().isSpace() || u",;:"_s.contains(text.back())))
        text.chop(1);
    return text.trimmed().toString();
}

QString folded(QStringView text) {
    return text.toString().normalized(QString::NormalizationForm_C).toCaseFolded().simplified();
}

} // namespace

VoiceSendMatch stripVoiceSendTrigger(const QString &text, const QString &trigger) {
    const QString phrase = folded(Kivi::normalizeVoiceSendTrigger(trigger));
    if (phrase.isEmpty())
        return {};
    const QStringView spoken = withoutTrailingNoise(text);
    for (qsizetype start = 0; start < spoken.size(); ++start) {
        if ((start == 0 || spoken.at(start - 1).isSpace()) && folded(spoken.sliced(start)) == phrase)
            return {true, withoutTrailingSeparators(spoken.first(start))};
    }
    return {};
}

bool voiceSendEligible(const VoiceSendSettings &settings, const VoiceSendTarget &target) {
    return settings.enabled && settings.autoPaste && target.valid && target.hasId && target.hasPid
           && target.hasTitle && target.hasApp && !target.self && !target.sensitive
           && (!target.sensitiveUnverified || settings.allowUnverifiedFocus);
}

VoiceSendDecision resolveVoiceSend(const QString &formatted, const QString &trigger, bool eligible,
                                   bool pressEnter, bool allowTerminals, bool targetTerminal,
                                   bool stoppedByTrigger) {
    VoiceSendDecision decision;
    decision.text = formatted;
    const VoiceSendMatch match = eligible ? stripVoiceSendTrigger(formatted, trigger) : VoiceSendMatch();
    if (!match.matched) {
        decision.warning = stoppedByTrigger;
        return decision;
    }
    decision.matched = true;
    decision.text = match.text;
    decision.terminalWithheld = pressEnter && targetTerminal && !allowTerminals;
    decision.submit = pressEnter && !decision.terminalWithheld;
    decision.emptyNoEnter = match.text.isEmpty() && !decision.submit;
    decision.warning = decision.terminalWithheld || decision.emptyNoEnter;
    return decision;
}

Message voiceSendWarning(const VoiceSendDecision &decision, const QString &formatted) {
    if (!decision.warning)
        return {};
    if (decision.terminalWithheld) {
        return decision.text.isEmpty()
                   ? Message{QT_TRANSLATE_NOOP("Kivi", "The trigger left no text to paste, and Kivi didn't press Enter in a terminal.")}
                   : Message{QT_TRANSLATE_NOOP("Kivi", "Kivi pasted the text without pressing Enter in a terminal. Turn on Enter in terminals in Settings to allow it.")};
    }
    if (decision.emptyNoEnter)
        return Message{QT_TRANSLATE_NOOP("Kivi", "Voice send is set not to press Enter, and the trigger left no text to paste.")};
    if (formatted.trimmed().isEmpty())
        return Message{QT_TRANSLATE_NOOP("Kivi", "Kivi stopped on the send word, but the final text was empty. Nothing was sent.")};
    return Message{QT_TRANSLATE_NOOP("Kivi", "Kivi stopped on the send word, but the final transcript did not end with it. Nothing was sent.")};
}

VoiceSend::VoiceSend(const Settings &settings, const VoiceSendTarget &target)
    : m_settings{settings.voiceSendEnabled,      settings.autoPaste,
                 settings.voiceSendAutoStop,     settings.voiceSendPressEnter,
                 settings.voiceSendAllowTerminals, settings.voiceSendAllowUnverifiedFocus},
      m_target(target) {
    if (Kivi::isValidVoiceSendTrigger(settings.voiceSendTrigger))
        m_trigger = Kivi::normalizeVoiceSendTrigger(settings.voiceSendTrigger);
    const bool possible = !m_trigger.isEmpty() && voiceSendEligible(m_settings, m_target);
    m_needsFocusCheck = possible && !m_target.terminal;
    m_eligible = possible && m_target.terminal;
}

void VoiceSend::focusChecked(bool sensitive, bool unverified) {
    m_target.sensitive = sensitive;
    m_target.sensitiveUnverified = unverified;
    m_eligible = voiceSendEligible(m_settings, m_target);
}

bool VoiceSend::eligible(const Settings &now) const {
    return m_eligible && now.voiceSendEnabled && now.autoPaste;
}

bool VoiceSend::shouldStop(const QString &partial, const Settings &now) {
    m_stoppedByTrigger = m_settings.autoStop && eligible(now) && stripVoiceSendTrigger(partial, m_trigger).matched;
    return m_stoppedByTrigger;
}

VoiceSendDecision VoiceSend::resolve(const QString &formatted, const Settings &now) const {
    return resolveVoiceSend(formatted, m_trigger, eligible(now), m_settings.pressEnter, m_settings.allowTerminals,
                            m_target.terminal, m_stoppedByTrigger);
}

} // namespace kivi::take
