#pragma once

#include "core/timings.h"
#include "desktop/backends.h"

#include <QMutex>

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
};

// The one place that decides what is typed into other apps.
class Paster {
public:
    Paster(Clipboard &clipboard, KeySender &keys, WindowTracker &windows, AccessibilityReader &reader,
           PasteTimings timings = {});

    // Whether a shortcut of Kivi's own is still held down.
    void setHotkeyHeld(std::function<bool()> held) { m_hotkeyHeld = std::move(held); }
    // Told while a delivery sits out a held shortcut, and only reads may be served.
    void setOnWaiting(std::function<void(bool waiting)> waiting) { m_onWaiting = std::move(waiting); }

    DeliveryResult deliver(const Delivery &delivery);
    bool copy(const QString &text);

    // Copies the app's selection with its copy shortcut and puts the clipboard
    // back. Never sent to a terminal when `allowTerminal` is false.
    CopyProbe copySelection(const FocusedWindow &window, bool allowTerminal, int timeoutMs);

    // What Kivi itself put on the clipboard lately, which history must not record.
    bool wrote(const QString &text) const;

private:
    enum class Stage { BeforePaste, BeforeReturn };
    bool refused(const Delivery &delivery, const std::optional<FocusedWindow> &current, Stage stage,
                 DeliveryResult *result);
    DeliveryResult pasteText(const Delivery &delivery, std::optional<FocusedWindow> current);
    DeliveryResult pressReturnOnly(const Delivery &delivery, const std::optional<FocusedWindow> &current);
    DeliveryResult leaveOnClipboard(const QString &text);
    bool passwordFocused(const std::optional<FocusedWindow> &current);
    DeliveryResult leaveUntyped(const Delivery &delivery);
    bool replacementRefused(const Replaced &replaced, const std::optional<FocusedWindow> &current,
                            DeliveryResult *result);
    void restore(const ClipboardContent &content);
    // Waits until no key would join the chord, for a held shortcut of Kivi's own
    // as long as `shortcutMs`.
    bool waitForKeys(int shortcutMs);
    void waitForReaders();
    bool own(const QString &text, bool transient);
    void remember(const QString &text);
    void rememberText(const Formats &formats);

    Clipboard &m_clipboard;
    KeySender &m_keys;
    WindowTracker &m_windows;
    AccessibilityReader &m_reader;
    PasteTimings m_timings;
    std::function<bool()> m_hotkeyHeld;
    std::function<void(bool)> m_onWaiting;
    mutable QMutex m_writtenLock; // wrote() is asked from another thread
    QList<QPair<qint64, QString>> m_written;
};

// The clipboard formats for plain text. A transient one is marked so clipboard
// managers leave it out of their history.
Formats textFormats(const QString &text, bool transient = false);

} // namespace kivi::desktop
