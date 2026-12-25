#pragma once

#include "core/hotkey_chords.h"
#include "core/types.h"

#include <QString>

#include <optional>

namespace kivi::ui {

enum class HotkeyRisk { Ok, Warn, Blocked };

struct HotkeyVerdict {
    HotkeyRisk risk = HotkeyRisk::Ok;
    Message message;
};

// Said once after Kivi replaced a Hey Kivi key that clashed with the Kivi key.
Message heyMovedNotice(const kivi::core::HotkeyChord &moved);

// Whether a chord is allowed, and the sentence that says why not.
// A clash this class cannot know for certain is not reported.
class HotkeyRules {
public:
    static HotkeyVerdict assess(const kivi::core::HotkeyChord &chord);
    static Message refusal(const kivi::core::HotkeyChord &talk, const kivi::core::HotkeyChord &hey, bool editingHey);
    static Message overlap(const kivi::core::HotkeyChord &talk, const kivi::core::HotkeyChord &hey);
    static kivi::core::HotkeyChord heyFallback(const kivi::core::HotkeyChord &talk,
                                               const kivi::core::HotkeyChord &heyDefault);
    static bool pasteLastOk(const kivi::core::HotkeyChord &paste, const kivi::core::HotkeyChord &talk,
                            const std::optional<kivi::core::HotkeyChord> &hey);
    static Message describe(const kivi::core::HotkeyChord &chord);

    struct HeyBinding {
        std::optional<kivi::core::HotkeyChord> chord;
        std::optional<QString> stored;
        bool repaired = false;
    };
    static HeyBinding loadHey(const std::optional<QString> &stored, const kivi::core::HotkeyChord &talk,
                              const kivi::core::HotkeyChord &heyDefault);

private:
    HotkeyRules() = delete;
};

} // namespace kivi::ui
