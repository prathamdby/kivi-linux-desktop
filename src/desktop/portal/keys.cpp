#include "desktop/portal/keys.h"

#include "desktop/portal/keycodes.h"
#include "desktop/portal/request.h"
#include "desktop/portal/session.h"
#include "desktop/session.h"
#include "desktop/wayland/connection.h"

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace kivi::desktop::portal {

namespace {

class PortalKeys : public KeySender {
public:
    PortalKeys(std::shared_ptr<Session> session, WaylandConnection &connection)
        : m_session(std::move(session)), m_connection(connection) {}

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
    bool pressReturn(const FocusedWindow &) override { return send({KEY_ENTER}); }
    void requestAccess() override {
        m_session->askAgain();
        m_session->ensure();
    }

private:
    static void refusal(Message *why) {
        if (why)
            why->source = QT_TRANSLATE_NOOP("Desktop", "Kivi isn't allowed to control the keyboard, so it can't paste.");
    }

    // Keycodes only: KWin types a keysym's letter without the held Ctrl.
    bool chord(uint32_t keysym, int usual, bool shift) {
        std::optional<int> key = keycodeFor(m_connection.keymap(), keysym);
        if (!key) {
            // GNOME maps the usual key itself; KDE would type another letter.
            if (currentSession().kde())
                return false;
            key = usual;
        }
        QList<int> keys{KEY_LEFTCTRL};
        if (shift)
            keys.append(KEY_LEFTSHIFT);
        keys.append(*key);
        return send(keys);
    }

    bool notify(int key, bool pressed) {
        const QDBusMessage reply = invoke(
            QLatin1String(kRemoteDesktop), QStringLiteral("NotifyKeyboardKeycode"),
            {QVariant::fromValue(m_session->path()), QVariantMap{}, key, pressed ? 1u : 0u});
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    // Presses in order, releases in reverse. A call that failed may still have
    // arrived, so every key tried is released. No session is started here: the
    // dialog would move the focus under the keys.
    bool send(const QList<int> &keys) {
        if (!m_session->active())
            return false;
        m_session->used();
        int pressed = 0;
        bool sent = true;
        while (sent && pressed < keys.size())
            sent = notify(keys.at(pressed++), true);
        while (pressed > 0)
            sent = notify(keys.at(--pressed), false) && sent;
        return sent;
    }

    const std::shared_ptr<Session> m_session;
    WaylandConnection &m_connection;
};

} // namespace

std::unique_ptr<KeySender> makeKeys(std::shared_ptr<Session> session, WaylandConnection &connection) {
    return std::make_unique<PortalKeys>(std::move(session), connection);
}

} // namespace kivi::desktop::portal
