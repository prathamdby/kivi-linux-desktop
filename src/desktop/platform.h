#pragma once

#include "core/timings.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <optional>

struct AudioInputDevice {
    QString name;
    QString description;
};

struct ActiveWindow {
    QString className;
    QString title;
    QString address;
    qint64 pid = 0;
    bool valid = false;
};

ActiveWindow parseActiveWindow(const QJsonObject &object);
ActiveWindow activeWindow(const QString &hyprctl = QStringLiteral("hyprctl"));

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data);
// Empty when the audio server has no microphone, no value when it cannot be read.
std::optional<QList<AudioInputDevice>> listAudioInputDevices();

bool isTerminalClass(const QString &className);

struct ClipboardFormat {
    QString mime;
    QByteArray data;
};

struct ClipboardSnapshot {
    QList<ClipboardFormat> formats;
    QString text;
    bool valid = false;
};

// All formats/types available on the Wayland clipboard, within per-item and
// total size caps. `restoreClipboardSnapshot` publishes the richest format
// (image > rich text > plain text) seen in the snapshot.
QStringList parseClipboardTypes(const QByteArray &output);
ClipboardSnapshot snapshotClipboard();
bool restoreClipboardSnapshot(const ClipboardSnapshot &snapshot);
bool readClipboard(QString *text);
bool setClipboard(const QString &text);

struct PasteOptions {
    bool submit = false;
    bool allowTerminalSubmit = false;
    bool allowUnverifiedFocus = false;
    // Use strict window identity and focused sensitive-field checks even when
    // no Return key follows.
    bool requireStrictTarget = false;
    // Wait after the paste shortcut before target revalidation and Return.
    int settleMs = Kivi::kTimings.desktop.pasteSettle;
};

struct PasteResult {
    bool ok = false;
    bool pasted = false;
    bool submitted = false;
    bool copied = false;
    bool restored = false;
    bool payloadOnClipboard = false;
    // pasted, copied, sent, target_changed, target_unverified, sensitive_target,
    // sensitive_unverified, terminal_target, clipboard_failed, empty,
    // paste_failed, return_failed
    QString code;
    QString message;
    QString destination;
};
Q_DECLARE_METATYPE(PasteResult)

// Password managers, lock/credential prompts, remote sessions and similar
// targets where a blind synthetic paste is never safe.
bool isSensitivePasteClass(const QString &className);
bool isSensitivePasteTarget(const ActiveWindow &window);
bool pasteTargetsMatch(const ActiveWindow &expected, const ActiveWindow &current);
// Matches stable Hyprland identity: address, pid, and class.
bool pasteTargetsMatchStable(const ActiveWindow &expected, const ActiveWindow &current);
// Requires a Hyprland window address, pid, class, and title match.
bool pasteTargetsMatchStrict(const ActiveWindow &expected, const ActiveWindow &current);

// Copies the active app's selection with the platform copy shortcut, reads
// the clipboard, and restores the previous clipboard (all formats).
QString captureClipboardSelection(const ActiveWindow &window, int timeoutMs = Kivi::kTimings.desktop.copySelection);

// Copies text to the clipboard and, when autoPaste is on, verifies the target,
// sends the paste shortcut, and restores the previous clipboard only while
// Kivi still owns the selection.
PasteResult pasteToActiveApp(const QString &text, bool autoPaste,
                             const ActiveWindow &expectedTarget = ActiveWindow(),
                             bool targetIsSelf = false, const PasteOptions &options = PasteOptions());
