#pragma once

#include "desktop/backends.h"

#include <QMutex>

#include <functional>

namespace kivi::desktop {

struct PasteTimings {
    int sensitiveFocus = 300;  // budget for asking accessibility about the focused field
    int readersQuiet = 60;     // no request for this long: clipboard watchers have read
    int readersMax = 400;
    int keyRelease = 2000;     // how long held keys may delay the shortcut
    int modifierRelease = 250; // after a shortcut's release, for its other keys to come up
    int confirm = 2500;        // how long the app has to ask for the text
    int settle = 300;          // between the paste and Enter
};

// The one place that decides what is typed into other apps.
class Paster {
public:
    Paster(Clipboard &clipboard, KeySender &keys, WindowTracker &windows, AccessibilityReader &reader,
           PasteTimings timings = {});

    // Whether a shortcut of Kivi's own is still held down.
    void setHotkeyHeld(std::function<bool()> held) { m_hotkeyHeld = std::move(held); }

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
    bool replacementRefused(const Replaced &replaced, const std::optional<FocusedWindow> &current,
                            DeliveryResult *result);
    void restore(const ClipboardContent &content);
    bool waitForKeys();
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
    mutable QMutex m_writtenLock; // wrote() is asked from another thread
    QList<QPair<qint64, QString>> m_written;
};

// The clipboard formats for plain text. A transient one is marked so clipboard
// managers leave it out of their history.
Formats textFormats(const QString &text, bool transient = false);

} // namespace kivi::desktop
