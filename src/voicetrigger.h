#pragma once

#include <QString>

namespace Kivi {

constexpr int kVoiceSendTriggerMaxCodePoints = 64;

// Settings captured when a dictation session begins.
struct VoiceSendSettings {
    bool enabled = false;
    bool autoPaste = true;
    bool autoStop = true;
    bool pressEnter = true;
    bool allowTerminals = false;
    bool allowUnverifiedFocus = false;
};

// Facts about the target at session start.
struct VoiceSendTarget {
    bool valid = false;
    bool hasAddress = false;
    bool hasPid = false;
    bool hasTitle = false;
    bool hasClass = false;
    bool self = false;
    bool sensitive = false;
    bool sensitiveUnverified = false;
    bool terminal = false;
};

// Facts about the take itself.
struct VoiceSendContext {
    bool editMode = false;
    bool retry = false;
    bool unsafe = false;
};

struct VoiceSendMatch {
    bool matched = false;
    // Formatted text with the trigger and adjacent clause separators removed.
    QString text;
};

struct VoiceSendDecision {
    bool matched = false;
    bool submit = false;
    bool warning = false;
    bool emptyNoEnter = false;
    bool terminalWithheld = false;
    QString text;
};

// Trims, collapses whitespace, and strips surrounding punctuation. Returns a
// normalized phrase that may be empty when the input has no word content.
QString normalizeVoiceSendTrigger(const QString &value);

// Requires 1 to 64 code points and at least one letter or number.
bool isValidVoiceSendTrigger(const QString &value);

// Matches the phrase only at the start or after whitespace. Trailing
// punctuation is ignored. Removes the trigger and clause separators from the
// returned text while preserving the original case of the payload.
VoiceSendMatch stripVoiceSendTrigger(const QString &text, const QString &trigger);

bool shouldStopForVoiceSend(const QString &partial, const QString &trigger, bool eligible, bool autoStop);

bool voiceSendEligible(const VoiceSendSettings &settings, const VoiceSendTarget &target,
                       const VoiceSendContext &context);

// Resolves the final formatted transcript against the trigger. Raw fallback is
// never accepted here. `pending` means an interim suffix stopped the take.
VoiceSendDecision resolveVoiceSendFinal(const QString &formatted, const QString &trigger,
                                        bool eligible, bool pressEnter, bool allowTerminals,
                                        bool targetTerminal, bool pending);

} // namespace Kivi
