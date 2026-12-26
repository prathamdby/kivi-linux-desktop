#include "desktop/paste.h"

#include "desktop/loop.h"
#include "desktop/targets.h"

#include <QCoreApplication>
#include <QThread>

namespace kivi::desktop {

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
    : m_clipboard(clipboard), m_keys(keys), m_guard(windows, reader, timings.sensitiveFocus), m_timings(timings) {}

// Remembered before the clipboard changes, since history may hear of it at once.
bool Paster::own(const QString &text, bool transient) {
    m_written.add(text);
    if (m_clipboard.own(textFormats(text, transient)))
        return true;
    m_written.removeLast();
    return false;
}

bool Paster::copy(const QString &text) {
    return own(text, false);
}

DeliveryResult Paster::deliver(const Delivery &delivery,
                               const std::function<void(const DeliveryResult &)> &answer) {
    std::optional<Pasted> pasted;
    const DeliveryResult result = send(delivery, pasted);
    if (answer)
        answer(result);
    if (pasted) {
        // An app may read well after the chord, and others read before it does.
        serveFor(int(qMax<qint64>(0, m_timings.restoreDelay - pasted->since.elapsed())));
        restore(pasted->previous);
    }
    return result;
}

DeliveryResult Paster::send(const Delivery &delivery, std::optional<Pasted> &pasted) {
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

    const std::optional<FocusedWindow> current = m_guard.window();
    if (PasteGuard::isKiviInFront(current))
        return m_guard.passwordFocused(current) ? PasteGuard::passwordRefusal() : leaveUntyped(delivery);
    if (const auto refusal = m_guard.refusal(delivery, current, PasteGuard::Stage::BeforePaste))
        return *refusal;
    return hasText ? pasteText(delivery, pasted) : pressReturnOnly(delivery);
}

DeliveryResult Paster::leaveOnClipboard(const QString &text) {
    if (!copy(text))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not copy the text to the clipboard for pasting."));
    return failed(QT_TRANSLATE_NOOP("Desktop", "Copied. Press Ctrl+V."));
}

DeliveryResult Paster::leaveUntyped(const Delivery &delivery) {
    if (delivery.text.isEmpty())
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    return leaveOnClipboard(delivery.text);
}

std::optional<ClipboardContent> Paster::takeClipboard(const QString &text) {
    ClipboardContent previous;
    // A copy made while the clipboard managers read is saved and taken over too.
    for (int attempt = 0; attempt < 2; ++attempt) {
        previous = m_clipboard.save();
        if (!own(text, true))
            return std::nullopt;
        waitForReaders();
        if (m_clipboard.owns())
            break;
    }
    return previous;
}

DeliveryResult Paster::pasteText(const Delivery &delivery, std::optional<Pasted> &pasted) {
    Message why;
    if (!m_keys.ready(&why))
        return leaveOnClipboard(delivery.text);
    // Held for a newer dictation: this text stays queued while that is spoken.
    if (!waitForKeys(m_timings.shortcutHeld))
        return leaveOnClipboard(delivery.text);
    // Taken after the wait, so a copy made meanwhile is the one that comes back.
    const std::optional<ClipboardContent> previous = takeClipboard(delivery.text);
    if (!previous)
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not copy the text to the clipboard for pasting."));

    // Everything above took time, so look again right before typing.
    const std::optional<FocusedWindow> current = m_guard.window();
    std::optional<DeliveryResult> refusal;
    if (PasteGuard::isKiviInFront(current)) {
        if (!m_guard.passwordFocused(current))
            return leaveUntyped(delivery);
        refusal = PasteGuard::passwordRefusal();
    }
    if (!refusal)
        refusal = m_guard.refusal(delivery, current, PasteGuard::Stage::BeforePaste);
    if (!refusal && delivery.replaces)
        refusal = m_guard.replacementRefusal(*delivery.replaces, current);
    if (!refusal && !m_guard.stillThere(current))
        refusal = PasteGuard::windowRefusal(PasteGuard::Stage::BeforePaste);
    if (!refusal && !m_clipboard.owns()) {
        refusal = failed(QT_TRANSLATE_NOOP(
            "Desktop", "The clipboard changed, so Kivi did not paste. Your text is still in Kivi."));
    }
    if (refusal) {
        restore(*previous);
        return *refusal;
    }

    serveNow();
    const quint64 before = m_clipboard.requests();
    QElapsedTimer since;
    since.start();
    if (!m_keys.paste(current, current && isTerminalApp(current->appId)))
        return leaveOnClipboard(delivery.text);
    if (!m_clipboard.reportsRequests()
        || !waitUntil([&] { return m_clipboard.requests() > before; }, m_timings.confirm)) {
        if (m_clipboard.owns())
            return leaveOnClipboard(delivery.text);
        return failed(QT_TRANSLATE_NOOP(
            "Desktop", "The clipboard changed, so Kivi couldn't confirm the paste. Your text is still in Kivi."));
    }
    waitForReaders();
    pasted = Pasted{*previous, since};
    return delivery.pressReturn ? pressEnterAfterPaste(delivery) : delivered();
}

DeliveryResult Paster::pressEnterAfterPaste(const Delivery &delivery) {
    serveFor(m_timings.settle);
    // A shortcut pressed for the next dictation would join Enter.
    const bool keysUp = waitForKeys(m_timings.shortcutHeld);
    const std::optional<FocusedWindow> current = m_guard.window();
    if (const auto refusal = m_guard.refusal(delivery, current, PasteGuard::Stage::BeforeReturn))
        return *refusal;
    if (!m_guard.stillThere(current))
        return PasteGuard::windowRefusal(PasteGuard::Stage::BeforeReturn);

    DeliveryResult result = delivered();
    result.submitted = keysUp && m_keys.pressReturn(*current);
    if (!result.submitted)
        result.error.source = QT_TRANSLATE_NOOP("Desktop", "Kivi pasted the text but could not press Enter.");
    return result;
}

DeliveryResult Paster::pressReturnOnly(const Delivery &delivery) {
    Message why;
    if (!m_keys.ready(&why) || !waitForKeys(m_timings.shortcutHeld))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    const std::optional<FocusedWindow> current = m_guard.window();
    if (PasteGuard::isKiviInFront(current))
        return m_guard.passwordFocused(current) ? PasteGuard::passwordRefusal() : leaveUntyped(delivery);
    if (const auto refusal = m_guard.refusal(delivery, current, PasteGuard::Stage::BeforePaste))
        return *refusal;
    if (!m_guard.stillThere(current))
        return PasteGuard::windowRefusal(PasteGuard::Stage::BeforePaste);
    if (!m_keys.pressReturn(*current))
        return failed(QT_TRANSLATE_NOOP("Desktop", "Could not press Enter."));
    DeliveryResult result = delivered();
    result.submitted = true;
    return result;
}

void Paster::restore(const ClipboardContent &content) {
    // A newer copy wins.
    if (m_clipboard.owns())
        putBack(content);
}

void Paster::putBack(const ClipboardContent &content) {
    if (!content.restorable())
        return;
    if (content.formats.isEmpty()) {
        m_clipboard.clear();
        return;
    }
    // What goes back on the clipboard is not a new copy either.
    m_written.add(content.formats);
    m_clipboard.own(content.formats);
}

CopyProbe Paster::copySelection(const FocusedWindow &window, bool allowTerminal, int timeoutMs,
                                const std::function<void(const CopyProbe &)> &answer) {
    CopyProbe probe;
    const auto answered = [&] {
        if (answer)
            answer(probe);
        return probe;
    };
    const bool terminal = isTerminalApp(window.appId);
    Message why;
    // A probe is for what is selected now, so it does not wait out a held shortcut.
    if (PasteGuard::isKiviInFront(window) || isSensitiveWindow(window) || (terminal && !allowTerminal)
        || !m_keys.ready(&why) || !waitForKeys(m_timings.keyRelease))
        return answered();
    const std::optional<FocusedWindow> current = m_guard.window();
    if (!current || !isSameApp(window, *current))
        return answered();

    const ClipboardContent previous = m_clipboard.save();
    const auto copiedWithin = m_clipboard.nextCopy();
    if (!m_guard.stillThere(current) || !m_keys.copy(*current, terminal))
        return answered();
    if (!copiedWithin(timeoutMs)) {
        probe.outcome = CopyProbe::Nothing;
        answered();
        // A busy app copies late, and its selection must not stay on the clipboard.
        if (previous.restorable() && copiedWithin(m_timings.lateCopy) && m_guard.stillThere(current)) {
            if (const std::optional<QString> late = m_clipboard.text())
                m_written.add(*late);
            putBack(previous);
        }
        return probe;
    }
    const std::optional<QString> selected = m_clipboard.text();
    if (selected) {
        probe.outcome = selected->isEmpty() ? CopyProbe::Nothing : CopyProbe::Text;
        probe.text = *selected;
        m_written.add(*selected);
    }
    // The app owns the clipboard now, so put the old content back over it.
    putBack(previous);
    return answered();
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

} // namespace kivi::desktop
