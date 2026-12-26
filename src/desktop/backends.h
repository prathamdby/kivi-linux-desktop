#pragma once

#include "core/ports.h"

#include <QByteArray>
#include <QList>
#include <QObject>

#include <optional>

namespace kivi::desktop {

struct Format {
    QString mime;
    QByteArray data;
    bool operator==(const Format &other) const { return mime == other.mime && data == other.data; }
};
using Formats = QList<Format>;

inline constexpr qsizetype kMaxFormatBytes = 48 * 1024 * 1024;
inline constexpr qsizetype kMaxClipboardBytes = 64 * 1024 * 1024;

struct ClipboardContent {
    Formats formats;       // none when the clipboard was empty
    bool complete = false; // false: something could not be read or is over the cap

    // What could be read goes back. Nothing read is not the same as empty.
    bool restorable() const { return complete || !formats.isEmpty(); }
};

class Clipboard : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual ClipboardContent save() = 0;
    // Replaces the clipboard with every format at once. Kivi serves them until
    // someone else copies.
    virtual bool own(const Formats &formats) = 0;
    virtual bool clear() = 0;
    // True while nobody has copied anything since own().
    virtual bool owns() = 0;
    // Whether this clipboard sees apps ask for what Kivi owns. Without that a
    // paste cannot be confirmed.
    virtual bool reportsRequests() const = 0;
    // How many times an app has asked for the text Kivi owns.
    virtual quint64 requests() const = 0;
    virtual std::optional<QString> text() = 0;
    // Whether what is there now is marked as secret, as password managers do.
    virtual bool markedSecret() { return false; }
    virtual void setWatched(bool on) = 0;
    // Listens for another app's next copy from now on. The result serves events
    // until that copy is made or the time is up, and says which.
    virtual std::function<bool(int timeoutMs)> nextCopy();

signals:
    void copied(); // another app set the clipboard; never for what it marks as secret
    void watchFailed(const Message &why); // watching stopped working
};

class KeySender {
public:
    virtual ~KeySender() = default;
    // Whether keys can be sent now. May ask the person for permission, so it
    // is only called when something is about to be typed.
    virtual bool ready(Message *why) = 0;
    // The same, without ever asking: for the status lines.
    virtual bool available(Message *why) { return ready(why); }
    virtual bool paste(const std::optional<FocusedWindow> &window, bool terminal) = 0;
    // Copy and Return are only ever sent to a known window.
    virtual bool copy(const FocusedWindow &window, bool terminal) = 0;
    virtual bool pressReturn(const FocusedWindow &window) = 0;
    // Whether modifier keys are physically down, where the display server says.
    virtual std::optional<bool> modifiersHeld() { return std::nullopt; }
    // Lets go of held modifiers, where the display server allows it.
    virtual void releaseModifiers() {}
    // True when a chord is not joined by keys that are held down meanwhile.
    virtual bool replacesHeldModifiers() const { return false; }
    // Asks again for a permission the person refused.
    virtual void requestAccess() {}
};

enum class Identity {
    Full,     // app id, title, window id and process id
    NoPid,    // no process id
    NameOnly, // app id and title only
    None,
};

class WindowTracker : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual std::optional<FocusedWindow> current() = 0;
    virtual Identity identity() const = 0;

signals:
    void changed();
};

// What the accessibility tree says about the focused app. A missing window
// means "whichever window is active".
class AccessibilityReader {
public:
    virtual ~AccessibilityReader() = default;
    virtual Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &window, int budgetMs) = 0;
    virtual Selection selection(const std::optional<FocusedWindow> &window, int budgetMs) = 0;
    virtual Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &window, int budgetMs) = 0;
    virtual FieldState focusedField(const std::optional<FocusedWindow> &window, int budgetMs) = 0;
    // Selects, or with length 0 places the caret, in the field with this id if it
    // is still the focused one.
    virtual bool selectText(const std::optional<FocusedWindow> &window, const QString &fieldId, int start,
                            int length, int budgetMs) = 0;
    virtual std::optional<FocusedWindow> activeWindow(int budgetMs) = 0;
};

} // namespace kivi::desktop
