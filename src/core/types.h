#pragma once

#include "core/hotkey_chords.h"

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <chrono>
#include <functional>
#include <optional>

struct DeletionPurge {
    QString owner;
    QString id;
    QDateTime beforeUtc;
    QString orgId;
    QString workspaceId;
    bool accountWide = false;
};

struct AccountScope {
    QString userId, orgId, workspaceId;
    bool operator==(const AccountScope &other) const {
        return userId == other.userId && orgId == other.orgId && workspaceId == other.workspaceId;
    }
};

// Text the service shows to a person.
struct Message {
    QByteArray source = {}; // English text and catalog key, marked with QT_TRANSLATE_NOOP
    QStringList args = {};
    QString raw = {}; // server text, shown as is

    static Message text(const QString &shown) { return Message{{}, {}, shown}; }
    bool isEmpty() const { return source.isEmpty() && raw.isEmpty(); }
    QString english() const;
};

using Reply = std::function<void(bool ok, const QJsonObject &result, const Message &error)>;
// One command: the request as received, and where its reply goes.
using Handler = std::function<void(const QJsonObject &request, Reply reply)>;

using BearerCallback = std::function<void(bool ok, const QString &bearer, const QString &error)>;
// `status` is 0 when no HTTP reply arrived.
using ApiCallback = std::function<void(bool ok, int status, const QJsonObject &json, const QString &error)>;

struct FocusedWindow {
    QString appId, title, id;
    qint64 pid = 0;
};

struct Selection {
    bool sensitive = false;
    QString text;
};

// The focused text field, as Hey Kivi reads it.
struct FieldState {
    bool answered = false, secure = false, editable = false, terminal = false;
    QString id;
    std::optional<QString> value;
    int caret = -1;
    int selectionStart = -1;
    QString selection;
    QJsonObject wire;
};

// What a copy shortcut got out of a window.
struct CopyProbe {
    enum Outcome { Text, Nothing, Unknown };
    Outcome outcome = Unknown;
    QString text;
};

// The clock every key edge is stamped with: milliseconds that only go forward,
// the same in every process.
inline qint64 monotonicMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// A shortcut pressed or released, where the desktop layer grabs it itself.
struct HotkeyEvent {
    enum Action { Dictate, Edit, PasteLast, Cancel }; // Cancel is Escape, while grabbed
    Action action = Dictate;
    bool pressed = false;
    qint64 at = 0; // monotonicMs() of the key itself
};

// The chords to bind. Empty: not bound.
struct Shortcuts {
    std::optional<kivi::core::HotkeyChord> dictate, edit, pasteLast;
};

// What the desktop really bound for one action.
struct BoundShortcut {
    enum Change { Here, Dialog, Config }; // Kivi rebinds it, the desktop asks, or the person edits a config
    HotkeyEvent::Action action = HotkeyEvent::Dictate;
    bool bound = false;
    QString keys;      // as this desktop names them
    bool hold = false; // the release arrives, so holding works
    Change change = Here;
    QStringList lines; // Config only
    Message problem;   // why it is not bound
};

// One line of Settings: whether a job works on this desktop.
struct DesktopStatus {
    QString job;
    bool ok = false;
    Message detail;
    QStringList bindings; // lines to paste into a compositor config
};

// A selection a delivery overwrites.
struct Replaced {
    QString fieldId; // FieldState::id
    QString selection;
};

struct Delivery {
    QString text;
    std::optional<FocusedWindow> target; // window the take started in
    bool targetIsKivi = false;           // then copy only
    bool autoPaste = true;
    bool pressReturn = false;       // voice send
    bool requireSameWindow = false; // voice send
    bool allowTerminalReturn = false;
    bool allowUnverifiedFocus = false;
    // Set: paste only while that field still has exactly this selected, and add
    // no spacing. Otherwise the delivery fails.
    std::optional<Replaced> replaces = {};
};

// `error` with `ok` false says why nothing was pasted; with `ok` true, what was
// pasted without Enter being pressed.
struct DeliveryResult {
    bool ok = false;
    bool submitted = false;
    Message error;
};
