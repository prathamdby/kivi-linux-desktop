#include "desktop/platform.h"
#include "desktop/screencontext.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcess>
#include <QSet>
#include <QThread>

#include <linux/input-event-codes.h>

ActiveWindow parseActiveWindow(const QJsonObject &object) {
    ActiveWindow window;
    window.className = object.value(QStringLiteral("class")).toString();
    window.title = object.value(QStringLiteral("title")).toString();
    window.address = object.value(QStringLiteral("address")).toString().trimmed();
    window.pid = object.value(QStringLiteral("pid")).toVariant().toLongLong();
    window.valid = !window.className.isEmpty() || !window.title.isEmpty();
    return window;
}

ActiveWindow activeWindow(const QString &hyprctl) {
    QProcess process;
    process.start(hyprctl, {QStringLiteral("-j"), QStringLiteral("activewindow")});
    if (!process.waitForFinished(Kivi::kTimings.desktop.probeCommand)) {
        process.kill();
        return ActiveWindow();
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return ActiveWindow();
    const QJsonDocument document = QJsonDocument::fromJson(process.readAllStandardOutput());
    return document.isObject() ? parseActiveWindow(document.object()) : ActiveWindow();
}

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data) {
    QList<AudioInputDevice> devices;
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isArray())
        return devices;
    QSet<QString> seen;
    for (const QJsonValue &value : document.array()) {
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        const QString name = object.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty() || seen.contains(name))
            continue;
        const QString monitorSource = object.value(QStringLiteral("monitor_source")).toString();
        const QString description = object.value(QStringLiteral("description")).toString().trimmed();
        if (!monitorSource.isEmpty() || name.endsWith(QStringLiteral(".monitor"), Qt::CaseInsensitive)
            || description.startsWith(QStringLiteral("Monitor of "), Qt::CaseInsensitive))
            continue;
        seen.insert(name);
        devices.append(AudioInputDevice{name, description});
    }
    return devices;
}

std::optional<QList<AudioInputDevice>> listAudioInputDevices() {
    std::optional<QList<AudioInputDevice>> listed;
    QProcess process;
    process.start(QStringLiteral("pactl"), {QStringLiteral("-f"), QStringLiteral("json"), QStringLiteral("list"),
                                           QStringLiteral("sources")});
    if (process.waitForFinished(Kivi::kTimings.desktop.listCommand) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        listed = parsePactlSourcesJson(process.readAllStandardOutput());
        if (!listed->isEmpty())
            return listed;
    }

    QProcess fallback;
    fallback.start(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"),
                                            QStringLiteral("sources")});
    QList<AudioInputDevice> devices;
    if (!fallback.waitForFinished(Kivi::kTimings.desktop.listCommand) || fallback.exitStatus() != QProcess::NormalExit || fallback.exitCode() != 0)
        return listed;
    for (const QByteArray &line : fallback.readAllStandardOutput().split('\n')) {
        const QList<QByteArray> parts = line.trimmed().split('\t');
        if (parts.size() < 2)
            continue;
        const QString name = QString::fromUtf8(parts.at(1)).trimmed();
        if (name.isEmpty() || name.endsWith(QStringLiteral(".monitor"), Qt::CaseInsensitive))
            continue;
        devices.append(AudioInputDevice{name, name});
    }
    return devices;
}

bool isTerminalClass(const QString &className) {
    static const QStringList terminals{
        QStringLiteral("kitty"), QStringLiteral("alacritty"), QStringLiteral("foot"),
        QStringLiteral("wezterm"), QStringLiteral("ghostty"), QStringLiteral("xterm"),
        QStringLiteral("konsole"), QStringLiteral("gnome-terminal"), QStringLiteral("org.gnome.terminal"),
        QStringLiteral("termite"), QStringLiteral("st-256color"), QStringLiteral("urxvt"),
        QStringLiteral("rxvt"), QStringLiteral("tilix"), QStringLiteral("sakura"),
        QStringLiteral("terminator"), QStringLiteral("tabby"), QStringLiteral("console"),
        QStringLiteral("ptyxis"), QStringLiteral("xfce4-terminal"), QStringLiteral("qterminal"),
        QStringLiteral("lxterminal"), QStringLiteral("mate-terminal"), QStringLiteral("guake"),
        QStringLiteral("tilda"), QStringLiteral("yakuake"), QStringLiteral("kgx"),
        QStringLiteral("blackbox"), QStringLiteral("io.elementary.terminal"),
        QStringLiteral("terminal"),
    };
    const QString lower = className.toLower();
    for (const QString &terminal : terminals) {
        if (lower.contains(terminal))
            return true;
    }
    return false;
}

bool readClipboard(QString *text) {
    QProcess process;
    process.start(QStringLiteral("wl-paste"), {QStringLiteral("--no-newline")});
    if (!process.waitForFinished(Kivi::kTimings.desktop.shortCommand)) {
        process.kill();
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return false;
    if (text)
        *text = QString::fromUtf8(process.readAllStandardOutput());
    return true;
}

bool setClipboard(const QString &text) {
    QProcess process;
    process.start(QStringLiteral("wl-copy"), {});
    if (!process.waitForStarted(Kivi::kTimings.desktop.shortCommand))
        return false;
    process.write(text.toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(Kivi::kTimings.desktop.listCommand)) {
        // wl-copy serves the selection in the background on some versions.
        process.kill();
        process.waitForFinished(Kivi::kTimings.desktop.commandKill);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

namespace {

constexpr int kMaxClipboardFormatBytes = 4 * 1024 * 1024;
constexpr int kMaxClipboardTotalBytes = 8 * 1024 * 1024;

bool runClipboardRead(const QString &mime, QByteArray *data) {
    QProcess process;
    process.start(QStringLiteral("wl-paste"), {QStringLiteral("--no-newline"), QStringLiteral("--type"), mime});
    if (!process.waitForFinished(Kivi::kTimings.desktop.probeCommand)) {
        process.kill();
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return false;
    const QByteArray bytes = process.readAllStandardOutput();
    if (bytes.size() > kMaxClipboardFormatBytes)
        return false;
    if (data)
        *data = bytes;
    return true;
}

bool isTextMime(const QString &mime) {
    return mime == QLatin1String("text/plain;charset=utf-8")
           || mime == QLatin1String("UTF8_STRING")
           || mime == QLatin1String("text/plain")
           || mime == QLatin1String("STRING") || mime.startsWith(QStringLiteral("text/"));
}

QString restoreMime(const ClipboardSnapshot &snapshot) {
    for (const QString &preferred :
         {QStringLiteral("image/png"), QStringLiteral("image/jpeg"), QStringLiteral("image/webp"),
          QStringLiteral("text/html"), QStringLiteral("text/plain;charset=utf-8"),
          QStringLiteral("UTF8_STRING"), QStringLiteral("text/plain")}) {
        for (const ClipboardFormat &format : snapshot.formats) {
            if (format.mime.compare(preferred, Qt::CaseInsensitive) == 0)
                return format.mime;
        }
    }
    return snapshot.formats.isEmpty() ? QString() : snapshot.formats.first().mime;
}

bool setClipboardBytes(const QByteArray &bytes, const QString &mime) {
    QProcess process;
    QStringList args;
    if (!mime.isEmpty())
        args << QStringLiteral("--type") << mime;
    process.start(QStringLiteral("wl-copy"), args);
    if (!process.waitForStarted(Kivi::kTimings.desktop.shortCommand))
        return false;
    process.write(bytes);
    process.closeWriteChannel();
    if (!process.waitForFinished(Kivi::kTimings.desktop.listCommand)) {
        process.kill();
        process.waitForFinished(Kivi::kTimings.desktop.commandKill);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool runWtype(const QStringList &args) {
    QProcess process;
    process.start(QStringLiteral("wtype"), args);
    if (!process.waitForStarted(Kivi::kTimings.desktop.shortCommand))
        return false;
    if (!process.waitForFinished(Kivi::kTimings.desktop.listCommand)) {
        process.kill();
        process.waitForFinished(Kivi::kTimings.desktop.commandKill);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

// wtype numbers keys from evdev code 1 in order of first use, so releasing
// never-pressed placeholders first puts the key on its usual code, which
// XWayland needs. GTK 3 ignores the last code, so VoidSymbol follows the key.
// Adapted from Hex; see NOTICE.
bool sendKey(const QStringList &modifiers, const QString &key, int evdevCode) {
    QStringList args;
    for (int code = 1; code < evdevCode; ++code)
        args << QStringLiteral("-p") << QStringLiteral("U%1").arg(0x2460 + code - 1, 0, 16);
    for (const QString &modifier : modifiers)
        args << QStringLiteral("-M") << modifier;
    args << QStringLiteral("-k") << key;
    for (auto modifier = modifiers.crbegin(); modifier != modifiers.crend(); ++modifier)
        args << QStringLiteral("-m") << *modifier;
    args << QStringLiteral("-p") << QStringLiteral("VoidSymbol");
    return runWtype(args);
}

bool sendChord(bool terminal, const QString &key, int evdevCode) {
    QStringList modifiers{QStringLiteral("ctrl")};
    if (terminal)
        modifiers << QStringLiteral("shift");
    return sendKey(modifiers, key, evdevCode);
}

bool sendPasteShortcut(bool terminal) {
    return sendChord(terminal, QStringLiteral("v"), KEY_V);
}

bool sendReturnKey() {
    return sendKey({}, QStringLiteral("Return"), KEY_ENTER);
}

Kivi::ScreenTarget screenTargetForWindow(const ActiveWindow &window) {
    Kivi::ScreenTarget target;
    target.pid = window.pid;
    target.appClass = window.className;
    target.appName = window.className;
    target.windowTitle = window.title;
    return target;
}

Kivi::SensitiveFocus sensitiveFocusForWindow(const ActiveWindow &window) {
    if (!window.valid)
        return Kivi::SensitiveFocus::Unknown;
    return Kivi::probeSensitiveFocus(screenTargetForWindow(window), Kivi::kTimings.desktop.sensitiveFocus);
}

} // namespace

QStringList parseClipboardTypes(const QByteArray &output) {
    QStringList types;
    for (const QByteArray &line : output.split('\n')) {
        const QString mime = QString::fromUtf8(line).trimmed();
        if (!mime.isEmpty() && !types.contains(mime) && types.size() < 16)
            types.append(mime);
    }
    return types;
}

ClipboardSnapshot snapshotClipboard() {
    ClipboardSnapshot snapshot;
    QProcess list;
    list.start(QStringLiteral("wl-paste"), {QStringLiteral("--list-types")});
    QStringList types;
    if (list.waitForFinished(Kivi::kTimings.desktop.monitors) && list.exitStatus() == QProcess::NormalExit && list.exitCode() == 0)
        types = parseClipboardTypes(list.readAllStandardOutput());
    if (types.isEmpty()) {
        QString text;
        if (readClipboard(&text)) {
            snapshot.text = text;
            snapshot.formats.append(
                ClipboardFormat{QStringLiteral("text/plain;charset=utf-8"), text.toUtf8()});
            snapshot.valid = true;
        }
        return snapshot;
    }
    qsizetype total = 0;
    for (const QString &mime : types) {
        QByteArray data;
        if (!runClipboardRead(mime, &data))
            continue;
        if (total + data.size() > kMaxClipboardTotalBytes)
            continue;
        total += data.size();
        snapshot.formats.append(ClipboardFormat{mime, data});
    }
    snapshot.valid = !snapshot.formats.isEmpty();
    for (const QString &preferred :
         {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"),
          QStringLiteral("text/plain"), QStringLiteral("STRING")}) {
        for (const ClipboardFormat &format : snapshot.formats) {
            if (format.mime.compare(preferred, Qt::CaseInsensitive) == 0 && !format.data.isEmpty()) {
                snapshot.text = QString::fromUtf8(format.data);
                break;
            }
        }
        if (!snapshot.text.isEmpty())
            break;
    }
    if (snapshot.text.isEmpty()) {
        for (const ClipboardFormat &format : snapshot.formats) {
            if (isTextMime(format.mime) && !format.data.isEmpty()) {
                snapshot.text = QString::fromUtf8(format.data);
                break;
            }
        }
    }
    if (snapshot.text.isEmpty()) {
        QString text;
        if (readClipboard(&text))
            snapshot.text = text;
    }
    return snapshot;
}

bool restoreClipboardSnapshot(const ClipboardSnapshot &snapshot) {
    if (!snapshot.valid)
        return false;
    const QString mime = restoreMime(snapshot);
    for (const ClipboardFormat &format : snapshot.formats) {
        if (format.mime == mime)
            return setClipboardBytes(format.data, format.mime);
    }
    return !snapshot.text.isEmpty() && setClipboard(snapshot.text);
}

bool isSensitivePasteClass(const QString &className) {
    static const QStringList denied{
        QStringLiteral("keepass"), QStringLiteral("bitwarden"), QStringLiteral("1password"),
        QStringLiteral("lastpass"), QStringLiteral("protonpass"), QStringLiteral("dashlane"),
        QStringLiteral("enpass"), QStringLiteral("seahorse"), QStringLiteral("kwallet"),
        QStringLiteral("gnome-keyring"), QStringLiteral("pinentry"), QStringLiteral("polkit"),
        QStringLiteral("hyprlock"), QStringLiteral("swaylock"), QStringLiteral("gtklock"),
        QStringLiteral("i3lock"), QStringLiteral("xscreensaver"), QStringLiteral("gnome-screensaver"),
        QStringLiteral("xfce4-screensaver"), QStringLiteral("remmina"), QStringLiteral("freerdp"),
        QStringLiteral("virt-viewer"), QStringLiteral("virt-manager"), QStringLiteral("looking-glass"),
        QStringLiteral("gnucash"), QStringLiteral("homebank"),
    };
    const QString lower = className.toLower();
    for (const QString &entry : denied) {
        if (lower.contains(entry))
            return true;
    }
    return false;
}

bool isSensitivePasteTarget(const ActiveWindow &window) {
    if (!window.valid)
        return false;
    if (isSensitivePasteClass(window.className))
        return true;
    const QString title = window.title.toLower();
    for (const QString &marker :
         {QStringLiteral("password"), QStringLiteral("passphrase"), QStringLiteral("pin entry"),
          QStringLiteral("unlock keyring"), QStringLiteral("private browsing"),
          QStringLiteral("private window"), QStringLiteral("incognito window"),
          QStringLiteral("credentials")}) {
        if (title.contains(marker))
            return true;
    }
    return false;
}

bool pasteTargetsMatch(const ActiveWindow &expected, const ActiveWindow &current) {
    if (!expected.valid || !current.valid)
        return false;
    if (expected.pid > 0 && current.pid > 0) {
        if (expected.pid != current.pid)
            return false;
        if (!expected.className.isEmpty() && !current.className.isEmpty())
            return expected.className.compare(current.className, Qt::CaseInsensitive) == 0;
        return true;
    }
    if (!expected.className.isEmpty() && !current.className.isEmpty()) {
        if (expected.className.compare(current.className, Qt::CaseInsensitive) != 0)
            return false;
        return expected.title.isEmpty() || current.title.isEmpty() || expected.title == current.title;
    }
    return !expected.title.isEmpty() && expected.title == current.title;
}

bool pasteTargetsMatchStable(const ActiveWindow &expected, const ActiveWindow &current) {
    if (!expected.valid || !current.valid)
        return false;
    if (expected.address.isEmpty() || current.address.isEmpty()
        || expected.address.compare(current.address, Qt::CaseInsensitive) != 0)
        return false;
    if (expected.pid <= 0 || current.pid <= 0 || expected.pid != current.pid)
        return false;
    if (expected.className.isEmpty() || current.className.isEmpty()
        || expected.className.compare(current.className, Qt::CaseInsensitive) != 0)
        return false;
    return true;
}

bool pasteTargetsMatchStrict(const ActiveWindow &expected, const ActiveWindow &current) {
    if (!pasteTargetsMatchStable(expected, current))
        return false;
    if (expected.title.isEmpty() || current.title.isEmpty() || expected.title != current.title)
        return false;
    return true;
}

QString captureClipboardSelection(const ActiveWindow &window, int timeoutMs) {
    const ClipboardSnapshot before = snapshotClipboard();
    QString previous;
    if (!readClipboard(&previous))
        previous = before.text;
    sendChord(window.valid && isTerminalClass(window.className), QStringLiteral("c"), KEY_C);

    QString selected;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QThread::msleep(Kivi::kTimings.desktop.copySelectionPoll);
        QString current;
        if (!readClipboard(&current))
            continue;
        if (!current.isEmpty() && (previous.isEmpty() || current != previous)) {
            selected = current;
            break;
        }
    }
    if (!selected.isEmpty() && selected != previous) {
        QString current;
        if (readClipboard(&current) && current == selected) {
            if (before.valid)
                restoreClipboardSnapshot(before);
            else
                setClipboard(previous);
        }
    }
    return selected;
}

PasteResult pasteToActiveApp(const QString &text, bool autoPaste, const ActiveWindow &expectedTarget,
                             bool targetIsSelf, const PasteOptions &options) {
    PasteResult result;
    const bool submit = options.submit;
    const bool strictTarget = submit || options.requireStrictTarget;
    const bool hasText = !text.isEmpty();
    if (!hasText && !submit) {
        result.code = QStringLiteral("empty");
        result.message = QStringLiteral("No text to paste.");
        return result;
    }
    if (targetIsSelf) {
        if (!hasText) {
            result.code = QStringLiteral("empty");
            result.message = QStringLiteral("No text to paste.");
            return result;
        }
        if (!setClipboard(text)) {
            result.code = QStringLiteral("clipboard_failed");
            result.message = QStringLiteral("Could not copy to the clipboard.");
            return result;
        }
        result.ok = true;
        result.copied = true;
        result.payloadOnClipboard = true;
        result.destination = QStringLiteral("clipboard");
        result.code = QStringLiteral("copied");
        return result;
    }

    if (!autoPaste) {
        if (!hasText) {
            result.code = QStringLiteral("empty");
            result.message = QStringLiteral("No text to paste.");
            return result;
        }
        if (!setClipboard(text)) {
            result.code = QStringLiteral("clipboard_failed");
            result.message = QStringLiteral("Could not copy to the clipboard.");
            return result;
        }
        result.ok = true;
        result.copied = true;
        result.payloadOnClipboard = true;
        result.destination = QStringLiteral("clipboard");
        result.code = QStringLiteral("copied");
        return result;
    }

    if (strictTarget
        && (!expectedTarget.valid || expectedTarget.address.isEmpty() || expectedTarget.pid <= 0
            || expectedTarget.className.isEmpty() || expectedTarget.title.isEmpty())) {
        result.code = QStringLiteral("target_unverified");
        result.message = submit
                             ? QStringLiteral("Kivi needs a verified Hyprland window before pressing Enter.")
                             : QStringLiteral("Kivi needs a verified Hyprland window for voice send.");
        return result;
    }

    const auto matches = [&](const ActiveWindow &window, bool stableOnly) {
        if (!expectedTarget.valid)
            return true;
        if (!strictTarget)
            return window.valid && pasteTargetsMatch(expectedTarget, window);
        return stableOnly ? pasteTargetsMatchStable(expectedTarget, window)
                          : pasteTargetsMatchStrict(expectedTarget, window);
    };
    const auto terminalBlocked = [&](const ActiveWindow &window) {
        return submit && window.valid && isTerminalClass(window.className) && !options.allowTerminalSubmit;
    };
    const auto focusProbe = [&](const ActiveWindow &window) {
        if (!strictTarget || !window.valid || isTerminalClass(window.className))
            return Kivi::SensitiveFocus::Clear;
        return sensitiveFocusForWindow(window);
    };
    const auto rejectChangedOrSensitive = [&](const ActiveWindow &window, bool stableOnly,
                                              const QString &changedMessage,
                                              const QString &sensitiveMessage) -> bool {
        if (!matches(window, stableOnly)) {
            result.code = QStringLiteral("target_changed");
            result.message = changedMessage;
            return true;
        }
        if (window.valid && isSensitivePasteTarget(window)) {
            result.code = QStringLiteral("sensitive_target");
            result.message = sensitiveMessage;
            return true;
        }
        return false;
    };
    const auto probeBlocked = [&](const ActiveWindow &window, bool alreadyPasted) -> bool {
        const Kivi::SensitiveFocus focus = focusProbe(window);
        if (focus == Kivi::SensitiveFocus::Clear)
            return false;
        if (focus == Kivi::SensitiveFocus::Sensitive) {
            result.code = QStringLiteral("sensitive_target");
            result.message =
                alreadyPasted
                    ? QStringLiteral("Kivi pasted the text but did not press Enter in a password or sensitive field.")
                    : QStringLiteral(
                          "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it.");
            return true;
        }
        if (options.allowUnverifiedFocus)
            return false;
        result.code = QStringLiteral("sensitive_unverified");
        result.message =
            alreadyPasted
                ? QStringLiteral(
                      "Kivi pasted the text but could not verify the focused field, so it did not press Enter.")
                : QStringLiteral(
                      "Kivi couldn't verify the focused field, so it did not paste or press Enter.");
        return true;
    };

    ActiveWindow current = activeWindow();
    if (rejectChangedOrSensitive(
            current, false, QStringLiteral("The active window changed. Your text is still in Kivi."),
            QStringLiteral(
                "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it.")))
        return result;
    if (terminalBlocked(current)) {
        result.code = QStringLiteral("terminal_target");
        result.message = QStringLiteral("Kivi won't press Enter in a terminal.");
        return result;
    }
    if (!hasText) {
        if (strictTarget) {
            if (probeBlocked(current, false))
                return result;
            current = activeWindow();
            if (rejectChangedOrSensitive(
                    current, false, QStringLiteral("The active window changed. Your text is still in Kivi."),
                    QStringLiteral(
                        "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it.")))
                return result;
            if (terminalBlocked(current)) {
                result.code = QStringLiteral("terminal_target");
                result.message = QStringLiteral("Kivi won't press Enter in a terminal.");
                return result;
            }
        }
        result.destination = !current.className.isEmpty() ? current.className : current.title;
        if (!sendReturnKey()) {
            result.code = QStringLiteral("return_failed");
            result.message = QStringLiteral("Could not press Enter.");
            return result;
        }
        result.ok = true;
        result.submitted = true;
        result.code = QStringLiteral("sent");
        return result;
    }

    const ClipboardSnapshot snapshot = snapshotClipboard();
    if (!setClipboard(text)) {
        result.code = QStringLiteral("clipboard_failed");
        result.message = QStringLiteral("Could not copy the text to the clipboard for pasting.");
        return result;
    }
    const auto restoreOwned = [&] {
        QString currentText;
        const bool stillOwned = readClipboard(&currentText) && currentText == text;
        if (stillOwned && snapshot.valid && restoreClipboardSnapshot(snapshot))
            result.restored = true;
        result.payloadOnClipboard = stillOwned && !result.restored;
    };

    const ActiveWindow afterPublish = activeWindow();
    if (rejectChangedOrSensitive(
            afterPublish, false, QStringLiteral("The active window changed. Your text is still in Kivi."),
            QStringLiteral(
                "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."))) {
        restoreOwned();
        return result;
    }
    if (terminalBlocked(afterPublish)) {
        restoreOwned();
        result.code = QStringLiteral("terminal_target");
        result.message = QStringLiteral("Kivi won't press Enter in a terminal.");
        return result;
    }

    ActiveWindow verified = afterPublish;
    if (strictTarget) {
        if (probeBlocked(verified, false)) {
            restoreOwned();
            return result;
        }
        verified = activeWindow();
        if (rejectChangedOrSensitive(
                verified, false, QStringLiteral("The active window changed. Your text is still in Kivi."),
                QStringLiteral(
                    "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."))) {
            restoreOwned();
            return result;
        }
        if (terminalBlocked(verified)) {
            restoreOwned();
            result.code = QStringLiteral("terminal_target");
            result.message = QStringLiteral("Kivi won't press Enter in a terminal.");
            return result;
        }
    }
    const bool terminal = verified.valid && isTerminalClass(verified.className);
    result.destination = !verified.className.isEmpty() ? verified.className : verified.title;
    if (!sendPasteShortcut(terminal)) {
        restoreOwned();
        result.code = QStringLiteral("paste_failed");
        result.message = QStringLiteral(
            "Could not paste the text. Check that wtype is installed and the compositor supports the virtual keyboard.");
        return result;
    }

    if (!submit) {
        QThread::msleep(Kivi::kTimings.desktop.paste);
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        result.code = QStringLiteral("pasted");
        return result;
    }

    const int settleMs = qBound(0, options.settleMs, Kivi::kTimings.desktop.pasteSettleMax);
    if (settleMs > 0)
        QThread::msleep(static_cast<unsigned long>(settleMs));
    const ActiveWindow beforeReturn = activeWindow();
    if (rejectChangedOrSensitive(
            beforeReturn, true,
            QStringLiteral("Kivi pasted the text but did not press Enter because the active window changed."),
            QStringLiteral(
                "Kivi pasted the text but did not press Enter in a password or sensitive field."))) {
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        return result;
    }
    if (terminalBlocked(beforeReturn)) {
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        result.code = QStringLiteral("terminal_target");
        result.message = QStringLiteral("Kivi pasted the text but did not press Enter in a terminal.");
        return result;
    }
    if (probeBlocked(beforeReturn, true)) {
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        return result;
    }

    const ActiveWindow recheck = activeWindow();
    if (rejectChangedOrSensitive(
            recheck, true,
            QStringLiteral("Kivi pasted the text but did not press Enter because the active window changed."),
            QStringLiteral(
                "Kivi pasted the text but did not press Enter in a password or sensitive field."))) {
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        return result;
    }
    if (terminalBlocked(recheck)) {
        restoreOwned();
        result.ok = true;
        result.pasted = true;
        result.code = QStringLiteral("terminal_target");
        result.message = QStringLiteral("Kivi pasted the text but did not press Enter in a terminal.");
        return result;
    }

    const bool returned = sendReturnKey();
    restoreOwned();
    result.ok = true;
    result.pasted = true;
    result.submitted = returned;
    result.code = returned ? QStringLiteral("pasted") : QStringLiteral("return_failed");
    if (!returned)
        result.message = QStringLiteral("Kivi pasted the text but could not press Enter.");
    return result;
}
