#include "desktop/paste_guard.h"

#include "desktop/targets.h"

#include <QCoreApplication>

namespace kivi::desktop {

namespace {

// Once the text is in, a refusal only means Enter was not pressed.
DeliveryResult refusedAt(PasteGuard::Stage stage, const char *before, const char *after) {
    const bool pasted = stage == PasteGuard::Stage::BeforeReturn;
    DeliveryResult result = failed(pasted ? after : before);
    result.ok = pasted;
    return result;
}

DeliveryResult sensitiveRefusal(PasteGuard::Stage stage) {
    return refusedAt(
        stage,
        QT_TRANSLATE_NOOP("Desktop",
                          "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."),
        QT_TRANSLATE_NOOP("Desktop",
                          "Kivi pasted the text but did not press Enter in a password or sensitive field."));
}

} // namespace

DeliveryResult failed(const char *source) {
    DeliveryResult result;
    result.error.source = source;
    return result;
}

DeliveryResult delivered() {
    DeliveryResult result;
    result.ok = true;
    return result;
}

PasteGuard::PasteGuard(WindowTracker &windows, AccessibilityReader &reader, int sensitiveFocusMs)
    : m_windows(windows), m_reader(reader), m_sensitiveFocus(sensitiveFocusMs) {}

bool PasteGuard::isKiviInFront(const std::optional<FocusedWindow> &current) {
    return current && isKiviApp(current->appId);
}

bool PasteGuard::passwordFocused(const std::optional<FocusedWindow> &current) {
    return m_reader.sensitivity(current, m_sensitiveFocus) == Kivi::SensitiveFocus::Sensitive;
}

DeliveryResult PasteGuard::passwordRefusal() {
    return sensitiveRefusal(Stage::BeforePaste);
}

DeliveryResult PasteGuard::windowRefusal(Stage stage) {
    return refusedAt(stage,
                     QT_TRANSLATE_NOOP("Desktop", "The active window changed. Your text is still in Kivi."),
                     QT_TRANSLATE_NOOP(
                         "Desktop", "Kivi pasted the text but did not press Enter because the active window changed."));
}

std::optional<DeliveryResult> PasteGuard::refusal(const Delivery &delivery,
                                                  const std::optional<FocusedWindow> &current, Stage stage) {
    const bool pasted = stage == Stage::BeforeReturn;
    const bool strict = delivery.pressReturn || delivery.requireSameWindow;

    if (delivery.target) {
        // A title may change once the text is in (a chat adds "typing"), so
        // the check after pasting leaves the title out.
        const bool same = current
                          && (!strict ? isStillFocused(*delivery.target, *current)
                              : pasted ? isSameWindow(*delivery.target, *current)
                                       : isSameView(*delivery.target, *current));
        if (!same)
            return windowRefusal(stage);
    }

    if (current && isSensitiveWindow(*current))
        return sensitiveRefusal(stage);

    const bool terminal = current && isTerminalApp(current->appId);
    if (delivery.pressReturn && terminal && !delivery.allowTerminalReturn) {
        return refusedAt(stage, QT_TRANSLATE_NOOP("Desktop", "Kivi won't press Enter in a terminal."),
                         QT_TRANSLATE_NOOP("Desktop", "Kivi pasted the text but did not press Enter in a terminal."));
    }

    // A terminal exposes no password role, so there is nothing to ask.
    if (terminal)
        return std::nullopt;
    switch (m_reader.sensitivity(current, m_sensitiveFocus)) {
    case Kivi::SensitiveFocus::Sensitive:
        return sensitiveRefusal(stage);
    case Kivi::SensitiveFocus::Unknown:
        if (strict && !delivery.allowUnverifiedFocus) {
            return refusedAt(
                stage,
                QT_TRANSLATE_NOOP("Desktop",
                                  "Kivi couldn't verify the focused field, so it did not paste or press Enter."),
                QT_TRANSLATE_NOOP("Desktop", "Kivi pasted the text but could not verify the focused field, so it did "
                                             "not press Enter."));
        }
        break;
    case Kivi::SensitiveFocus::Clear:
        break;
    }
    return std::nullopt;
}

std::optional<DeliveryResult> PasteGuard::replacementRefusal(const Replaced &replaced,
                                                             const std::optional<FocusedWindow> &current) {
    const FieldState field = m_reader.focusedField(current, m_sensitiveFocus);
    if (!field.answered || field.secure) {
        return failed(QT_TRANSLATE_NOOP(
            "Desktop", "Kivi couldn't read the field again, so it did not replace the selection."));
    }
    if (field.id != replaced.fieldId || field.selection != replaced.selection)
        return failed(QT_TRANSLATE_NOOP("Desktop", "The selection changed, so Kivi did not replace it."));
    return std::nullopt;
}

bool PasteGuard::stillThere(const std::optional<FocusedWindow> &checked) {
    const std::optional<FocusedWindow> now = m_windows.current();
    if (!checked || !now)
        return !checked && !now;
    return isStillFocused(*checked, *now);
}

} // namespace kivi::desktop
