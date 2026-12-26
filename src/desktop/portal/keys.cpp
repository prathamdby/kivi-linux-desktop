#include "desktop/portal/keys.h"

#include "desktop/portal/keycodes.h"
#include "desktop/portal/request.h"
#include "desktop/portal/session.h"
#include "desktop/session.h"

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace kivi::desktop::portal {

namespace {

class PortalKeys : public KeySender {
public:
    PortalKeys(std::shared_ptr<Session> session, std::function<QByteArray()> keymap)
        : m_session(std::move(session)), m_keymap(std::move(keymap)) {}

    bool ready(Message *why) override {
        if (m_session->ensure())
            return true;
        refusal(why);
        return false;
    }
    bool available(Message *why) override {
        if (!m_session->refused())
            return true;
        refusal(why);
        return false;
    }
    bool paste(const std::optional<FocusedWindow> &, bool terminal) override {
        return chord(XKB_KEY_v, KEY_V, terminal);
    }
    bool copy(const FocusedWindow &, bool terminal) override { return chord(XKB_KEY_c, KEY_C, terminal); }
    bool pressReturn(const FocusedWindow &) override {
        const std::optional<int> key = keycodeFor(m_keymap(), XKB_KEY_Return, 0u);
        return send({key.value_or(KEY_ENTER)}, Encoding::Keycode);
    }
    void requestAccess() override {
        m_session->askAgain();
        m_session->ensure();
    }

private:
    enum class Encoding { Keycode, Keysym };

    static void refusal(Message *why) {
        if (why)
            why->source = QT_TRANSLATE_NOOP("Desktop", "Kivi isn't allowed to control the keyboard, so it can't paste.");
    }

    // Keycodes wherever one is certain: KWin types a keysym's letter without the
    // held Ctrl.
    bool chord(uint32_t letter, int usual, bool shift) {
        const QByteArray keymap = m_keymap();
        std::optional<int> key = keycodeFor(keymap, letter);
        if (!key && layoutsDisagree(keymap, letter)) {
            // Mutter finds a keysym in the active layout. KWin is asked which one that is.
            if (!currentSession().kde()) {
                QList<int> symbols{XKB_KEY_Control_L};
                if (shift)
                    symbols.append(XKB_KEY_Shift_L);
                symbols.append(int(letter));
                return send(symbols, Encoding::Keysym);
            }
            const std::optional<uint32_t> active = kdeActiveLayout();
            if (active)
                key = keycodeFor(keymap, letter, active);
        }
        if (!key) {
            // GNOME maps the usual key itself; KDE would type another letter.
            if (currentSession().kde())
                return false;
            key = usual;
        }
        // Options such as ctrl:swapcaps put Ctrl on another key.
        QList<int> keys{keycodeFor(keymap, XKB_KEY_Control_L, 0u).value_or(KEY_LEFTCTRL)};
        if (shift)
            keys.append(keycodeFor(keymap, XKB_KEY_Shift_L, 0u).value_or(KEY_LEFTSHIFT));
        keys.append(*key);
        return send(keys, Encoding::Keycode);
    }

    static std::optional<uint32_t> kdeActiveLayout() {
        const QDBusMessage reply = ask(QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.keyboard"), QStringLiteral("/Layouts"), QStringLiteral("org.kde.KeyboardLayouts"),
            QStringLiteral("getLayout")));
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return std::nullopt;
        return reply.arguments().constFirst().toUInt();
    }

    bool notify(int key, bool pressed, Encoding encoding) {
        const QString method = encoding == Encoding::Keycode ? QStringLiteral("NotifyKeyboardKeycode")
                                                             : QStringLiteral("NotifyKeyboardKeysym");
        const QDBusMessage reply =
            invoke(QLatin1String(kRemoteDesktop), method,
                   {QVariant::fromValue(m_session->path()), QVariantMap{}, key, pressed ? 1u : 0u});
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    // Presses in order, releases in reverse. A call that failed may still have
    // arrived, so every key tried is released. No session is started here: the
    // dialog would move the focus under the keys.
    bool send(const QList<int> &keys, Encoding encoding) {
        if (!m_session->active())
            return false;
        m_session->used();
        int pressed = 0;
        bool sent = true;
        while (sent && pressed < keys.size())
            sent = notify(keys.at(pressed++), true, encoding);
        while (pressed > 0)
            sent = notify(keys.at(--pressed), false, encoding) && sent;
        return sent;
    }

    const std::shared_ptr<Session> m_session;
    const std::function<QByteArray()> m_keymap;
};

} // namespace

std::unique_ptr<KeySender> makeKeys(std::shared_ptr<Session> session, std::function<QByteArray()> keymap) {
    return std::make_unique<PortalKeys>(std::move(session), std::move(keymap));
}

} // namespace kivi::desktop::portal
