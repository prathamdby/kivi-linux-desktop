#include "desktop/paste.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/targets.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QThread>

namespace kivi::desktop {

namespace {

// Two copies are the same when only trailing space tells them apart.
QString historyKey(const QString &text) {
    QString key = text.normalized(QString::NormalizationForm_C);
    qsizetype end = key.size();
    while (end > 0 && key.at(end - 1).isSpace())
        --end;
    key.truncate(end);
    return key;
}

Message message(const char *source) {
    Message out;
    out.source = source;
    return out;
}

DeliveryResult failed(const char *source) {
    DeliveryResult result;
    result.error = message(source);
    return result;
}

DeliveryResult delivered() {
    DeliveryResult result;
    result.ok = true;
    return result;
}

const char *const kSensitiveBefore = QT_TRANSLATE_NOOP(
    "Desktop", "Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it.");

// Typing with no window to check, or with Kivi's own in front, could put the
// text anywhere, a password field included.
bool mayTypeInto(const std::optional<FocusedWindow> &current) {
    return current && !isKiviApp(current->appId);
}

} // namespace

Formats textFormats(const QString &text, bool transient) {
    const QByteArray utf8 = text.toUtf8();
    Formats formats;
    for (const char *mime : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TEXT", "STRING"})
        formats.append({QString::fromLatin1(mime), utf8});
    if (transient)
        formats.append({QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret")});
    return formats;
}

Paster::Paster(Clipboard &clipboard, KeySender &keys, WindowTracker &windows, AccessibilityReader &reader,
               PasteTimings timings)
    : m_clipboard(clipboard), m_keys(keys), m_windows(windows), m_reader(reader), m_timings(timings) {}

// Remembered before the clipboard changes, since history may hear of it at once.
bool Paster::own(const QString &text, bool transient) {
    remember(text);
    if (m_clipboard.own(textFormats(text, transient)))
        return true;
    const QMutexLocker lock(&m_writtenLock);
    m_written.removeLast();
    return false;
}

bool Paster::copy(const QString &text) {
    return own(text, false);
}

DeliveryResult Paster::deliver(const Delivery &delivery) {
    const bool hasText = !delivery.text.isEmpty();
    if (!hasText && !delivery.pressReturn)
        return failed(QT_TRANSLATE_NOOP("Desktop", "No text to paste."));
    if (delivery.targetIsKivi || !delivery.autoPaste) {
        // Nothing gets typed, so nothing is replaced.
        if (delivery.replaces && hasText)
            return leaveOnClipboard(delivery.text);
        if (!hasText)
            return failed(QT_TRANSLATE_NOOP("Desktop", "No text to paste."));
        return copy(delivery.text) ? delivered()
                                   : failed(QT_TRANSLATE_NOOP("Desktop", "Could not copy to the clipboard."));
    }

    const bool strict = delivery.pressReturn || delivery.requireSameWindow;
    if (strict && (!delivery.target || !isVerifiable(*delivery.target))) {
        return delivery.pressReturn
                   ? failed(QT_TRANSLATE_NOOP("Desktop", "Kivi needs a verified window before pressing Enter."))
                   : failed(QT_TRANSLATE_NOOP("Desktop", "Kivi needs a verified window for voice send."));
    }

    const std::optional<FocusedWindow> current = m_windows.current();
    if (!mayTypeInto(current))
        return passwordFocused(current) ? failed(kSensitiveBefore) : leaveUntyped(delivery);
    DeliveryResult refusal;
    if (refused(delivery, current, Stage::BeforePaste, &refusal))
        return refusal;
    return hasText ? pasteText(delivery, current) : pressReturnOnly(delivery, current);
}

bool Paster::passwordFocused(const std::optional<FocusedWindow> &current) {
    return m_reader.sensitivity(current, m_timings.sensitiveFocus) == Kivi::SensitiveFocus::Sensitive;
}

DeliveryResult Paster::leaveUntyped(const Delivery &delivery) {
    if (delivery.text.isEmpty())
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    return leaveOnClipboard(delivery.text);
}

bool Paster::refused(const Delivery &delivery, const std::optional<FocusedWindow> &current, Stage stage,
                     DeliveryResult *result) {
    const bool pasted = stage == Stage::BeforeReturn;
    const bool strict = delivery.pressReturn || delivery.requireSameWindow;
    const auto refuse = [&](const char *before, const char *after) {
        *result = failed(pasted ? after : before);
        result->ok = pasted;
        return true;
    };

    if (delivery.target) {
        // A title may change once the text is in (a chat adds "typing"), so
        // the check after pasting leaves the title out.
        const bool same = current
                          && (!strict ? isSameApp(*delivery.target, *current)
                              : pasted ? isSameWindow(*delivery.target, *current)
                                       : isSameView(*delivery.target, *current));
        if (!same) {
            return refuse(
                QT_TRANSLATE_NOOP("Desktop", "The active window changed. Your text is still in Kivi."),
                QT_TRANSLATE_NOOP("Desktop",
                                  "Kivi pasted the text but did not press Enter because the active window changed."));
        }
    }

    const char *sensitiveAfter = QT_TRANSLATE_NOOP(
        "Desktop", "Kivi pasted the text but did not press Enter in a password or sensitive field.");
    if (current && isSensitiveWindow(*current))
        return refuse(kSensitiveBefore, sensitiveAfter);

    const bool terminal = current && isTerminalApp(current->appId);
    if (delivery.pressReturn && terminal && !delivery.allowTerminalReturn) {
        return refuse(QT_TRANSLATE_NOOP("Desktop", "Kivi won't press Enter in a terminal."),
                      QT_TRANSLATE_NOOP("Desktop", "Kivi pasted the text but did not press Enter in a terminal."));
    }

    // A terminal exposes no password role, so there is nothing to ask.
    if (terminal)
        return false;
    switch (m_reader.sensitivity(current, m_timings.sensitiveFocus)) {
    case Kivi::SensitiveFocus::Sensitive:
        return refuse(kSensitiveBefore, sensitiveAfter);
    case Kivi::SensitiveFocus::Unknown:
        if (strict && !delivery.allowUnverifiedFocus) {
            return refuse(
                QT_TRANSLATE_NOOP("Desktop",
                                  "Kivi couldn't verify the focused field, so it did not paste or press Enter."),
                QT_TRANSLATE_NOOP(
                    "Desktop", "Kivi pasted the text but could not verify the focused field, so it did not press Enter."));
        }
        break;
    case Kivi::SensitiveFocus::Clear:
        break;
    }
    return false;
}

// Pasting over a selection that is no longer the one asked about would destroy
// other text.
bool Paster::replacementRefused(const Replaced &replaced, const std::optional<FocusedWindow> &current,
                                DeliveryResult *result) {
    const FieldState field = m_reader.focusedField(current, m_timings.sensitiveFocus);
    if (!field.answered || field.secure) {
        *result = failed(QT_TRANSLATE_NOOP(
            "Desktop", "Kivi couldn't read the field again, so it did not replace the selection."));
        return true;
    }
    if (field.id != replaced.fieldId || field.selection != replaced.selection) {
        *result = failed(QT_TRANSLATE_NOOP("Desktop", "The selection changed, so Kivi did not replace it."));
        return true;
    }
    return false;
}

DeliveryResult Paster::leaveOnClipboard(const QString &text) {
    if (!copy(text))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not copy the text to the clipboard for pasting."));
    return failed(QT_TRANSLATE_NOOP("Desktop", "Copied. Press Ctrl+V."));
}

DeliveryResult Paster::pasteText(const Delivery &delivery, std::optional<FocusedWindow> current) {
    Message why;
    if (!m_keys.ready(&why))
        return leaveOnClipboard(delivery.text);

    const ClipboardContent previous = m_clipboard.save();
    if (!own(delivery.text, true))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not copy the text to the clipboard for pasting."));
    waitForReaders();
    // Held for a newer dictation: this text stays queued while that is spoken.
    if (!waitForKeys(m_timings.shortcutHeld))
        return leaveOnClipboard(delivery.text);

    // Everything above took time, so look again right before typing.
    current = m_windows.current();
    if (!mayTypeInto(current)) {
        if (!passwordFocused(current))
            return leaveUntyped(delivery);
        restore(previous);
        return failed(kSensitiveBefore);
    }
    DeliveryResult refusal;
    if (refused(delivery, current, Stage::BeforePaste, &refusal)) {
        restore(previous);
        return refusal;
    }

    if (delivery.replaces && replacementRefused(*delivery.replaces, current, &refusal)) {
        restore(previous);
        return refusal;
    }

    serveNow();
    const quint64 before = m_clipboard.requests();
    const bool terminal = current && isTerminalApp(current->appId);
    if (!m_keys.paste(current, terminal))
        return leaveOnClipboard(delivery.text);
    if (!m_clipboard.reportsRequests()
        || !waitUntil([&] { return m_clipboard.requests() > before; }, m_timings.confirm))
        return leaveOnClipboard(delivery.text);
    waitForReaders();

    if (!delivery.pressReturn) {
        restore(previous);
        return delivered();
    }

    serveFor(m_timings.settle);
    current = m_windows.current();
    if (refused(delivery, current, Stage::BeforeReturn, &refusal)) {
        restore(previous);
        return refusal;
    }
    const bool returned = current && m_keys.pressReturn(*current);
    restore(previous);
    DeliveryResult result = delivered();
    result.submitted = returned;
    if (!returned)
        result.error = message(QT_TRANSLATE_NOOP("Desktop", "Kivi pasted the text but could not press Enter."));
    return result;
}

DeliveryResult Paster::pressReturnOnly(const Delivery &delivery, const std::optional<FocusedWindow> &current) {
    Message why;
    if (!current || !m_keys.ready(&why) || !waitForKeys(m_timings.shortcutHeld))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    const std::optional<FocusedWindow> latest = m_windows.current();
    if (!mayTypeInto(latest))
        return passwordFocused(latest) ? failed(kSensitiveBefore) : leaveUntyped(delivery);
    DeliveryResult refusal;
    if (refused(delivery, latest, Stage::BeforePaste, &refusal))
        return refusal;
    if (!latest || !m_keys.pressReturn(*latest))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    DeliveryResult result = delivered();
    result.submitted = true;
    return result;
}

void Paster::restore(const ClipboardContent &content) {
    // A newer copy wins.
    if (!content.restorable() || !m_clipboard.owns())
        return;
    if (content.formats.isEmpty()) {
        m_clipboard.clear();
        return;
    }
    rememberText(content.formats);
    m_clipboard.own(content.formats);
}

CopyProbe Paster::copySelection(const FocusedWindow &window, bool allowTerminal, int timeoutMs) {
    CopyProbe probe;
    const bool terminal = isTerminalApp(window.appId);
    Message why;
    // A probe is for what is selected now, so it does not wait out a held shortcut.
    if (!mayTypeInto(window) || isSensitiveWindow(window) || (terminal && !allowTerminal) || !m_keys.ready(&why)
        || !waitForKeys(m_timings.keyRelease))
        return probe;
    const std::optional<FocusedWindow> current = m_windows.current();
    if (!current || !isSameApp(window, *current))
        return probe;

    const ClipboardContent previous = m_clipboard.save();
    const auto copiedWithin = m_clipboard.nextCopy();
    if (!m_keys.copy(*current, terminal))
        return probe;
    if (!copiedWithin(timeoutMs)) {
        probe.outcome = CopyProbe::Nothing;
        return probe;
    }
    const std::optional<QString> selected = m_clipboard.text();
    if (selected) {
        probe.outcome = selected->isEmpty() ? CopyProbe::Nothing : CopyProbe::Text;
        probe.text = *selected;
        remember(*selected);
    }
    // The app owns the clipboard now, so put the old content back over it.
    if (previous.restorable()) {
        if (previous.formats.isEmpty()) {
            m_clipboard.clear();
        } else {
            rememberText(previous.formats);
            m_clipboard.own(previous.formats);
        }
    }
    return probe;
}

bool Paster::waitForKeys(int shortcutMs) {
    if (m_keys.replacesHeldModifiers())
        return true;
    const auto held = [this] { return m_hotkeyHeld && m_hotkeyHeld(); };
    if (held()) {
        const auto interrupted = [] { return QThread::currentThread()->isInterruptionRequested(); };
        if (m_onWaiting)
            m_onWaiting(true);
        waitUntil([&] { return !held() || interrupted(); }, shortcutMs);
        if (m_onWaiting)
            m_onWaiting(false);
        if (held())
            return false;
        // Wayland does not say which keys are down, and the others may come up last.
        serveFor(m_timings.modifierRelease);
    }
    m_keys.releaseModifiers();
    return waitUntil([this] { return !m_keys.modifiersHeld().value_or(false); }, m_timings.keyRelease);
}

// Clipboard managers ask for new content at once. Their requests must be over
// before the shortcut, or they would pass for the app's.
void Paster::waitForReaders() {
    QElapsedTimer total, quiet;
    total.start();
    quiet.start();
    quint64 seen = m_clipboard.requests();
    waitUntil(
        [&] {
            if (m_clipboard.requests() != seen) {
                seen = m_clipboard.requests();
                quiet.restart();
            }
            return quiet.elapsed() >= m_timings.readersQuiet;
        },
        m_timings.readersMax);
}

// What goes back on the clipboard is not a new copy either.
void Paster::rememberText(const Formats &formats) {
    for (const Format &format : formats) {
        if (format.mime.startsWith(QLatin1String("text/plain")) || format.mime == QLatin1String("UTF8_STRING")
            || format.mime == QLatin1String("STRING"))
            remember(QString::fromUtf8(format.data));
    }
}

void Paster::remember(const QString &text) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 keep = Kivi::kTimings.desktop.ownClipboardWrite;
    const QMutexLocker lock(&m_writtenLock);
    m_written.removeIf([&](const auto &entry) { return now - entry.first > keep; });
    m_written.append({now, historyKey(text)});
}

bool Paster::wrote(const QString &text) const {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString key = historyKey(text);
    const QMutexLocker lock(&m_writtenLock);
    for (const auto &[at, written] : m_written) {
        if (now - at <= Kivi::kTimings.desktop.ownClipboardWrite && written == key)
            return true;
    }
    return false;
}

} // namespace kivi::desktop
