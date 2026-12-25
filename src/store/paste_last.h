#pragma once

#include "store/kivi_text_ring.h"

#include <QObject>
#include <QString>

#include <functional>
#include <optional>

namespace Kivi {

// Every user-visible string for paste-last, copied from the Windows app.
namespace PasteLastText {
QString settingsRowLabel();
QString settingsDescription();
QString sheetRowLabel();
QString invalidChordMessage();
QString bindFailedMessage();
QString bindConflictMessage();
QString registrationUnavailableMessage();
QString pasteSwitchedOffMessage();
QString pasteFailedMessage();
QString manualCopyBannerMessage();
} // namespace PasteLastText

// A Linux shortcut chord: at least one modifier plus exactly one key.
// Storage uses readable text such as "Ctrl+Alt+P"; parsing accepts modifiers
// in any order and case, plus aliases (Control, Meta/Mod4) and named keys.
struct KeyChord {
    enum Modifier { Ctrl = 1, Alt = 2, Shift = 4, Super = 8 };

    int modifiers = 0;
    QString key;

    bool isValid() const { return modifiers != 0 && !key.isEmpty(); }
    bool operator==(const KeyChord &other) const {
        return modifiers == other.modifiers && key == other.key;
    }
    bool operator!=(const KeyChord &other) const { return !(*this == other); }
};

// Parses a chord string. Empty input, modifier-only chords, multiple keys and
// unknown tokens return nullopt.
std::optional<KeyChord> parseKeyChord(const QString &text);

// Canonical text: modifiers in Ctrl, Super, Alt, Shift order, then the key
// (for example "Ctrl+Alt+P", "Super+Alt+E", "Alt+Space").
QString formatKeyChord(const KeyChord &chord);

bool isValidPasteLastChord(const QString &storage);

// The other global shortcuts paste-last must not collide with: the talk key
// (hotkeyChord), the edit key and the Hey Kivi key (heyKiviChord).
struct PasteLastReservedChords {
    QString talk;
    QString edit;
    QString heyKivi;
};

// Empty when storage is a valid paste-last chord that does not overlap a
// reserved chord; otherwise PasteLastText::invalidChordMessage(). Empty input
// is invalid here because clearing is a separate action. Values in `reserved`
// that are not modifier-plus-key chords (such as a lone talk modifier) are
// ignored.
QString validatePasteLastChord(const QString &storage,
                               const PasteLastReservedChords &reserved);

class PasteLastSettingsPort {
public:
    virtual ~PasteLastSettingsPort() = default;

    // Stored chord, or an empty string when unbound (null in settings.json).
    virtual QString chord() const = 0;
    // An empty chord clears the stored value.
    virtual bool setChord(const QString &chord) = 0;
};

// Stores only the "pasteLastChord" key in settings.json and preserves every
// other key. Step 2 can adapt the rewritten Settings store to
// PasteLastSettingsPort instead.
class PasteLastSettingsFile : public PasteLastSettingsPort {
public:
    explicit PasteLastSettingsFile(const QString &settingsFile = {});

    QString chord() const override;
    bool setChord(const QString &chord) override;
    QString lastError() const;

private:
    QString m_path;
    mutable QString m_lastError;
};

enum class HotkeyBindResult { Bound, Conflict, Unavailable };

// Global registration for the paste-last chord. An empty chord unbinds and
// must return Bound; registration should use a distinct hotkey id with key
// repeat disabled, as the Linux hotkey layer provides.
class PasteLastHotkeyPort {
public:
    virtual ~PasteLastHotkeyPort() = default;
    virtual HotkeyBindResult bind(const QString &chord) = 0;
};

struct PasteLastTarget {
    QString appId;
    QString title;
    QString windowId;
    qint64 pid = 0;
    bool ownProcess = false;

    bool pasteable() const { return !ownProcess && !windowId.isEmpty(); }
};

enum class PasteLastTakePhase { Rest, Idle, Done, EditDone, Busy };

struct PasteLastEligibility {
    bool signedIn = false;
    bool replayOpen = false;
    bool borrowedInput = false;
    PasteLastTakePhase takePhase = PasteLastTakePhase::Busy;

    bool permitted() const;
};

enum class PasteOutcome {
    Delivered,
    DeliveryUncertain,
    SwitchedOff,
    SecureFieldBlocked,
    Failed,
};

enum class PasteLastResult {
    Ignored,
    NotPermitted,
    StoreEmpty,
    Delivered,
    ManualCopy,
    SwitchedOff,
    Failed,
};

class PasteLastTimerPort {
public:
    virtual ~PasteLastTimerPort() = default;
    // Runs task after delayMs (at least 150 for injection releases).
    virtual void schedule(int delayMs, std::function<void()> task) = 0;
};

struct PasteLastDeps {
    PasteLastSettingsPort *settings = nullptr;
    PasteLastHotkeyPort *hotkey = nullptr;
    PasteLastTimerPort *timer = nullptr; // optional; a QTimer tied to the controller otherwise
    std::function<std::optional<KiviRingSnapshot>()> snapshot;
    std::function<bool(const KiviRingToken &)> isCurrent;
    std::function<PasteLastEligibility()> eligibility;
    std::function<std::optional<PasteLastTarget>()> frontmost;
    // Called with the snapshot text and target; invokes done once with the
    // paste pipeline outcome (synchronously or later).
    std::function<void(const QString &text, const PasteLastTarget &target,
                       std::function<void(PasteOutcome)> done)>
        insert;
    // Optional hook before insertion, mirroring Windows' host-write callback.
    std::function<void(const PasteLastTarget &target)> beforePaste;
};

// Windows PasteLastController without desktop dependencies. The hotkey layer,
// ring, foreground probe and paste pipeline are injected by step 2.
class PasteLastController : public QObject {
    Q_OBJECT

public:
    static constexpr int InjectionReleaseDelayMs = 150;

    explicit PasteLastController(PasteLastDeps deps, QObject *parent = nullptr);
    ~PasteLastController() override;

    // Binds a new chord (empty clears), writes settings on success and
    // restores the old binding on failure. Failures set error() to the
    // Windows bind-failure or registration-unavailable copy.
    bool bind(const QString &chord);

    // Suspend/resume for capture fields and other keyboard owners. Nesting is
    // counted; the hotkey stays unbound while any suspension or injection hold
    // remains.
    void suspend();
    void resume();

    // Used while Kivi types or pastes its own text. beginInjectionHold()
    // unbinds immediately and returns false when unbound, disposed or rejected.
    // endInjectionHold() releases no earlier than 150 ms later; nesting is
    // counted. A failed restore sets bindConflictMessage().
    bool beginInjectionHold();
    void endInjectionHold();

    // Hotkey handler: eligibility, snapshot, foreground target, current check
    // and paste insertion. Completion may be synchronous or asynchronous.
    void paste();

    // Unregisters the hotkey and stops further actions; pending injection
    // releases never rebind afterwards.
    void dispose();

    QString error() const;
    PasteLastResult lastResult() const;
    bool busy() const;
    bool disposed() const;
    int suspensionCount() const;
    int injectionHoldCount() const;

signals:
    void errorChanged();
    void stateChanged();
    void manualCopyBannerRequested(const QString &message);

private:
    QString storedChord() const;
    bool safeBind(const QString &chord);
    bool restoreStoredBinding();
    bool currentForPaste(const KiviRingToken &token) const;
    void setError(const QString &error);
    void setLastResult(PasteLastResult result);
    void completePaste(quint64 attempt, PasteOutcome outcome);
    void releaseInjectionHoldNow();

    PasteLastDeps m_deps;
    QString m_error;
    PasteLastResult m_lastResult = PasteLastResult::Ignored;
    bool m_busy = false;
    bool m_disposed = false;
    int m_suspensions = 0;
    int m_injectionHolds = 0;
    quint64 m_attempt = 0;
};

struct PasteLastSheetRow {
    bool visible = false;
    QString title;
    QString chord;
};

// Settings field and shortcuts-sheet data for paste-last. Holds the stored
// chord, validates input against the reserved talk/edit/Hey Kivi chords,
// drives the controller's binding, and exposes the Windows row copy and
// visibility rules.
class PasteLastSettingsModel : public QObject {
    Q_OBJECT

public:
    struct Deps {
        PasteLastSettingsPort *settings = nullptr;
        PasteLastController *controller = nullptr;
        PasteLastReservedChords reserved;
    };

    explicit PasteLastSettingsModel(Deps deps, QObject *parent = nullptr);

    QString chord() const;
    QString error() const;
    // Windows clear button visibility: hidden while no chord is stored.
    bool clearVisible() const;
    bool showsInShortcutsSheet() const;
    QString formattedChord() const;
    PasteLastSheetRow sheetRow() const;
    PasteLastReservedChords reservedChords() const;
    void setReservedChords(const PasteLastReservedChords &reserved);

    // Validates, canonicalizes, binds and persists. Invalid, modifier-only,
    // multi-key or reserved-overlapping input fails with
    // invalidChordMessage() and leaves stored and bound chords unchanged.
    // Registration conflicts and unavailable backends report the controller's
    // copy or registrationUnavailableMessage().
    bool submitChord(const QString &chord);
    // Clear button and Reset shortcuts: unbinds, stores null, clears the error.
    void clear();
    void reset();

    static QString settingsRowLabel();
    static QString settingsDescription();
    static QString sheetRowLabel();

signals:
    void chordChanged();
    void errorChanged();

private:
    void setError(const QString &error);

    Deps m_deps;
    QString m_chord;
    QString m_error;
};

} // namespace Kivi
