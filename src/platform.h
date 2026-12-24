#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

struct AudioInputDevice {
    QString name;
    QString description;
};

struct ActiveWindow {
    QString className;
    QString title;
    qint64 pid = 0;
    bool valid = false;
};

ActiveWindow parseActiveWindow(const QJsonObject &object);
ActiveWindow activeWindow(const QString &hyprctl = QStringLiteral("hyprctl"));

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data);
QList<AudioInputDevice> listAudioInputDevices();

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

struct PasteResult {
    bool ok = false;
    bool pasted = false;
    bool copied = false;
    bool restored = false;
    bool payloadOnClipboard = false;
    QString code; // pasted, copied, target_changed, sensitive_target, clipboard_failed, empty
    QString message;
    QString destination;
};
Q_DECLARE_METATYPE(PasteResult)

// Password managers, lock/credential prompts, remote sessions and similar
// targets where a blind synthetic paste is never safe.
bool isSensitivePasteClass(const QString &className);
bool isSensitivePasteTarget(const ActiveWindow &window);
bool pasteTargetsMatch(const ActiveWindow &expected, const ActiveWindow &current);

// Copies the active app's selection with the platform copy shortcut, reads
// the clipboard, and restores the previous clipboard (all formats).
QString captureClipboardSelection(const ActiveWindow &window, int timeoutMs = 450);

// Copies text to the clipboard and, when autoPaste is on, verifies the target,
// sends the paste shortcut, and restores the previous clipboard only while
// Kivi still owns the selection.
PasteResult pasteToActiveApp(const QString &text, bool autoPaste,
                             const ActiveWindow &expectedTarget = ActiveWindow(),
                             bool targetIsSelf = false);
