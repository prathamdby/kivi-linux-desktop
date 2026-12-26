#pragma once

#include "desktop/backends.h"

#include <optional>

namespace kivi::desktop {

DeliveryResult failed(const char *source);
DeliveryResult delivered();

// Decides whether keys may go to the window in front.
class PasteGuard {
public:
    enum class Stage { BeforePaste, BeforeReturn };

    PasteGuard(WindowTracker &windows, AccessibilityReader &reader, int sensitiveFocusMs);

    std::optional<FocusedWindow> window() { return m_windows.current(); }
    // False with no window to check, or with Kivi's own in front: the text
    // could land anywhere, a password field included.
    static bool mayTypeInto(const std::optional<FocusedWindow> &current);
    bool passwordFocused(const std::optional<FocusedWindow> &current);
    // Why this delivery must not go on in `current`, if it must not.
    std::optional<DeliveryResult> refusal(const Delivery &delivery, const std::optional<FocusedWindow> &current,
                                          Stage stage);
    // Pasting over a selection that is no longer the one asked about would
    // destroy other text.
    std::optional<DeliveryResult> replacementRefusal(const Replaced &replaced,
                                                     const std::optional<FocusedWindow> &current);
    // Whether the window that was checked still has the focus. The checks take
    // time, so this is asked last, right before the keys.
    bool stillThere(const std::optional<FocusedWindow> &checked);

    static DeliveryResult passwordRefusal();
    static DeliveryResult windowRefusal(Stage stage);

private:
    WindowTracker &m_windows;
    AccessibilityReader &m_reader;
    const int m_sensitiveFocus;
};

} // namespace kivi::desktop
