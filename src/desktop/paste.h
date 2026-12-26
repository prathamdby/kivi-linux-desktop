#pragma once

#include "core/timings.h"
#include "desktop/backends.h"
#include "desktop/own_writes.h"
#include "desktop/paste_guard.h"

#include <QElapsedTimer>

#include <functional>

namespace kivi::desktop {

struct PasteTimings {
    int sensitiveFocus = Kivi::kTimings.desktop.sensitiveFocus;
    int readersQuiet = Kivi::kTimings.desktop.readersQuiet;
    int readersMax = Kivi::kTimings.desktop.readersMax;
    int keyRelease = Kivi::kTimings.desktop.keyRelease;
    int shortcutHeld = Kivi::kTimings.desktop.shortcutHeld;
    int modifierRelease = Kivi::kTimings.desktop.modifierRelease;
    int confirm = Kivi::kTimings.desktop.pasteConfirm;
    int settle = Kivi::kTimings.desktop.pasteSettle;
    int restoreDelay = Kivi::kTimings.desktop.pasteRestoreDelay;
    int lateCopy = Kivi::kTimings.desktop.lateCopyWindow;
};

// Puts text into other apps, and takes their selection, through the clipboard.
class Paster {
public:
    Paster(Clipboard &clipboard, KeySender &keys, WindowTracker &windows, AccessibilityReader &reader,
           PasteTimings timings = {});

    // Whether a shortcut of Kivi's own is still held down.
    void setHotkeyHeld(std::function<bool()> held) { m_hotkeyHeld = std::move(held); }
    // Told while a delivery sits out a held shortcut, and only reads may be served.
    void setOnWaiting(std::function<void(bool waiting)> waiting) { m_onWaiting = std::move(waiting); }

    // `answer` hears the result as soon as it is known, before the clipboard is
    // put back.
    DeliveryResult deliver(const Delivery &delivery,
                           const std::function<void(const DeliveryResult &)> &answer = {});
    bool copy(const QString &text);

    // Copies the app's selection with its copy shortcut and puts the clipboard
    // back. Never sent to a terminal when `allowTerminal` is false. `answer`
    // hears the result before the wait for an app that copies late.
    CopyProbe copySelection(const FocusedWindow &window, bool allowTerminal, int timeoutMs,
                            const std::function<void(const CopyProbe &)> &answer = {});

    bool wrote(const QString &text) const { return m_written.contains(text); }

private:
    // A paste that went out, whose clipboard is still to be put back.
    struct Pasted {
        ClipboardContent previous;
        QElapsedTimer since;
    };

    DeliveryResult send(const Delivery &delivery, std::optional<Pasted> &pasted);
    DeliveryResult pasteText(const Delivery &delivery, std::optional<Pasted> &pasted);
    DeliveryResult pressEnterAfterPaste(const Delivery &delivery);
    DeliveryResult pressReturnOnly(const Delivery &delivery);
    DeliveryResult leaveOnClipboard(const QString &text);
    DeliveryResult leaveUntyped(const Delivery &delivery);
    // Owns `text` and returns what it replaced, or nothing if that failed.
    std::optional<ClipboardContent> takeClipboard(const QString &text);
    void restore(const ClipboardContent &content);
    void putBack(const ClipboardContent &content);
    // Waits until no key would join the chord, for a held shortcut of Kivi's own
    // as long as `shortcutMs`.
    bool waitForKeys(int shortcutMs);
    void waitForReaders();
    bool own(const QString &text, bool transient);

    Clipboard &m_clipboard;
    KeySender &m_keys;
    PasteGuard m_guard;
    PasteTimings m_timings;
    std::function<bool()> m_hotkeyHeld;
    std::function<void(bool)> m_onWaiting;
    OwnWrites m_written;
};

// The clipboard formats for plain text. A transient one is marked so clipboard
// managers leave it out of their history.
Formats textFormats(const QString &text, bool transient = false);

} // namespace kivi::desktop
