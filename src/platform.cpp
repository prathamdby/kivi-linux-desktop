#include "platform.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcess>
#include <QSet>
#include <QThread>

ActiveWindow parseActiveWindow(const QJsonObject &object) {
    ActiveWindow window;
    window.className = object.value(QStringLiteral("class")).toString();
    window.title = object.value(QStringLiteral("title")).toString();
    window.pid = object.value(QStringLiteral("pid")).toVariant().toLongLong();
    window.valid = !window.className.isEmpty() || !window.title.isEmpty();
    return window;
}

ActiveWindow activeWindow(const QString &hyprctl) {
    QProcess process;
    process.start(hyprctl, {QStringLiteral("-j"), QStringLiteral("activewindow")});
    if (!process.waitForFinished(900)) {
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

QList<AudioInputDevice> listAudioInputDevices() {
    QProcess process;
    process.start(QStringLiteral("pactl"), {QStringLiteral("-f"), QStringLiteral("json"), QStringLiteral("list"),
                                           QStringLiteral("sources")});
    if (process.waitForFinished(1200) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        const QList<AudioInputDevice> devices = parsePactlSourcesJson(process.readAllStandardOutput());
        if (!devices.isEmpty())
            return devices;
    }

    QProcess fallback;
    fallback.start(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"),
                                            QStringLiteral("sources")});
    QList<AudioInputDevice> devices;
    if (!fallback.waitForFinished(1200) || fallback.exitStatus() != QProcess::NormalExit || fallback.exitCode() != 0)
        return devices;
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
        QStringLiteral("terminator"), QStringLiteral("tabby"),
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
    if (!process.waitForFinished(600)) {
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
    if (!process.waitForStarted(600))
        return false;
    process.write(text.toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(1200)) {
        // wl-copy serves the selection in the background on some versions.
        process.kill();
        process.waitForFinished(100);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

namespace {

constexpr int kMaxClipboardFormatBytes = 4 * 1024 * 1024;
constexpr int kMaxClipboardTotalBytes = 8 * 1024 * 1024;

bool runClipboardRead(const QString &mime, QByteArray *data) {
    QProcess process;
    process.start(QStringLiteral("wl-paste"), {QStringLiteral("--type"), mime});
    if (!process.waitForFinished(900)) {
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
    if (!process.waitForStarted(600))
        return false;
    process.write(bytes);
    process.closeWriteChannel();
    if (!process.waitForFinished(1200)) {
        process.kill();
        process.waitForFinished(100);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

void sendChord(bool terminal, const QString &key) {
    QStringList args;
    args << QStringLiteral("-M") << QStringLiteral("ctrl");
    if (terminal)
        args << QStringLiteral("-M") << QStringLiteral("shift");
    args << QStringLiteral("-k") << key;
    if (terminal)
        args << QStringLiteral("-m") << QStringLiteral("shift");
    args << QStringLiteral("-m") << QStringLiteral("ctrl");
    QProcess process;
    process.start(QStringLiteral("wtype"), args);
    process.waitForFinished(1200);
}

void sendPasteShortcut(bool terminal) {
    sendChord(terminal, QStringLiteral("v"));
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
    if (list.waitForFinished(700) && list.exitStatus() == QProcess::NormalExit && list.exitCode() == 0)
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

QString captureClipboardSelection(const ActiveWindow &window, int timeoutMs) {
    const ClipboardSnapshot before = snapshotClipboard();
    QString previous = before.text;
    if (previous.isEmpty())
        readClipboard(&previous);
    sendChord(window.valid && isTerminalClass(window.className), QStringLiteral("c"));

    QString selected;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QThread::msleep(40);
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
                             bool targetIsSelf) {
    PasteResult result;
    if (text.isEmpty()) {
        result.code = QStringLiteral("empty");
        result.message = QStringLiteral("No text to paste.");
        return result;
    }
    if (targetIsSelf) {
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

    const ActiveWindow current = activeWindow();
    if (expectedTarget.valid && (!current.valid || !pasteTargetsMatch(expectedTarget, current))) {
        result.code = QStringLiteral("target_changed");
        result.message = QStringLiteral("The active window changed — your text is still in Kivi.");
        return result;
    }
    if (current.valid && isSensitivePasteTarget(current)) {
        result.code = QStringLiteral("sensitive_target");
        result.message =
            QStringLiteral("Kivi won't paste into a password or sensitive field — copy it from Kivi if you need it.");
        return result;
    }

    const ClipboardSnapshot snapshot = snapshotClipboard();
    if (!setClipboard(text)) {
        result.code = QStringLiteral("clipboard_failed");
        result.message = QStringLiteral("Could not copy the text to the clipboard for pasting.");
        return result;
    }

    const ActiveWindow afterPublish = activeWindow();
    if (expectedTarget.valid
        && (!afterPublish.valid || !pasteTargetsMatch(expectedTarget, afterPublish))) {
        QString clipboardText;
        if (readClipboard(&clipboardText) && clipboardText == text)
            restoreClipboardSnapshot(snapshot);
        result.code = QStringLiteral("target_changed");
        result.message = QStringLiteral("The active window changed — your text is still in Kivi.");
        return result;
    }
    if (afterPublish.valid && isSensitivePasteTarget(afterPublish)) {
        QString clipboardText;
        if (readClipboard(&clipboardText) && clipboardText == text)
            restoreClipboardSnapshot(snapshot);
        result.code = QStringLiteral("sensitive_target");
        result.message =
            QStringLiteral("Kivi won't paste into a password or sensitive field — copy it from Kivi if you need it.");
        return result;
    }

    result.destination = !afterPublish.className.isEmpty() ? afterPublish.className : afterPublish.title;
    sendPasteShortcut(afterPublish.valid && isTerminalClass(afterPublish.className));
    QThread::msleep(250);

    QString currentText;
    const bool stillOwned = readClipboard(&currentText) && currentText == text;
    if (stillOwned && snapshot.valid) {
        if (restoreClipboardSnapshot(snapshot))
            result.restored = true;
    }
    result.ok = true;
    result.pasted = true;
    result.payloadOnClipboard = stillOwned && !result.restored;
    result.code = QStringLiteral("pasted");
    return result;
}
