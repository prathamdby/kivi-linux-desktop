#pragma once

#include "core/message.h"

#include <QString>

struct Settings;

// Voice send: a word at the end of a dictation, "send" by default, that stops
// the recording and presses Enter after the paste.
namespace kivi::take {

struct VoiceSendSettings {
    bool enabled = false;
    bool autoPaste = true;
    bool autoStop = true;
    bool pressEnter = true;
    bool allowTerminals = false;
    bool allowUnverifiedFocus = false;
};

// What is known about the window the take started in.
struct VoiceSendTarget {
    bool valid = false;
    bool hasId = false;
    bool hasPid = false;
    bool hasTitle = false;
    bool hasApp = false;
    bool self = false;
    bool sensitive = false;
    bool sensitiveUnverified = false;
    bool terminal = false;
};

struct VoiceSendMatch {
    bool matched = false;
    QString text; // without the trigger and the separators before it
};

struct VoiceSendDecision {
    bool matched = false;
    bool submit = false;
    bool warning = false;
    bool emptyNoEnter = false;
    bool terminalWithheld = false;
    QString text;
};

// Trims, collapses whitespace, and strips surrounding punctuation.
QString normalizeVoiceSendTrigger(const QString &value);

// 1 to 64 code points with at least one letter or number.
bool isValidVoiceSendTrigger(const QString &value);

// Matches the phrase as whole words at the end of the text, ignoring case and
// trailing punctuation.
VoiceSendMatch stripVoiceSendTrigger(const QString &text, const QString &trigger);

bool voiceSendEligible(const VoiceSendSettings &settings, const VoiceSendTarget &target);

// `stoppedByTrigger`: a partial ending in the trigger is what stopped the take.
VoiceSendDecision resolveVoiceSend(const QString &formatted, const QString &trigger, bool eligible,
                                   bool pressEnter, bool allowTerminals, bool targetTerminal,
                                   bool stoppedByTrigger);

// The sentence shown when the trigger did less than expected; empty otherwise.
Message voiceSendWarning(const VoiceSendDecision &decision, const QString &formatted);

// Voice send for one dictation, with the settings it started with.
class VoiceSend {
public:
    VoiceSend() = default; // never eligible
    VoiceSend(const Settings &settings, const VoiceSendTarget &target);

    // The focused field still has to be checked for a password.
    bool needsFocusCheck() const { return m_needsFocusCheck; }
    void focusChecked(bool sensitive, bool unverified);

    // Both ask whether the settings still allow voice send now.
    bool shouldStop(const QString &partial, const Settings &now);
    VoiceSendDecision resolve(const QString &formatted, const Settings &now) const;

    const VoiceSendSettings &settings() const { return m_settings; }

private:
    bool eligible(const Settings &now) const;

    VoiceSendSettings m_settings;
    VoiceSendTarget m_target;
    QString m_trigger;
    bool m_eligible = false;
    bool m_needsFocusCheck = false;
    bool m_stoppedByTrigger = false;
};

} // namespace kivi::take
