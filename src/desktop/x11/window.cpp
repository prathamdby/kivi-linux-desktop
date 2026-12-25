#include "desktop/x11/window.h"

#include <cstdlib>

namespace kivi::desktop {

namespace {

class EwmhTracker : public WindowTracker {
public:
    explicit EwmhTracker(X11Connection &x) : m_x(x) {
        x.select(x.root(), XCB_EVENT_MASK_PROPERTY_CHANGE);
        x.listen(this, [this](const xcb_generic_event_t *event) {
            if ((event->response_type & 0x7f) != XCB_PROPERTY_NOTIFY)
                return;
            const auto *notify = reinterpret_cast<const xcb_property_notify_event_t *>(event);
            if (notify->window == m_x.root() && notify->atom == m_x.atom("_NET_ACTIVE_WINDOW"))
                emit changed();
        });
        x.flush();
    }

    std::optional<FocusedWindow> current() override {
        const QByteArray active = m_x.property(m_x.root(), m_x.atom("_NET_ACTIVE_WINDOW"));
        if (active.size() < qsizetype(sizeof(xcb_window_t)))
            return std::nullopt;
        const xcb_window_t window = *reinterpret_cast<const xcb_window_t *>(active.constData());
        if (window == XCB_WINDOW_NONE)
            return std::nullopt;

        FocusedWindow focused;
        focused.id = QStringLiteral("0x%1").arg(window, 0, 16);
        // WM_CLASS holds the instance and then the class, each ending in a zero.
        const QList<QByteArray> names = m_x.property(window, m_x.atom("WM_CLASS")).split('\0');
        if (names.size() > 1)
            focused.appId = QString::fromUtf8(names.at(1));
        QByteArray title = m_x.property(window, m_x.atom("_NET_WM_NAME"));
        focused.title = title.isEmpty() ? QString::fromLatin1(m_x.property(window, m_x.atom("WM_NAME")))
                                        : QString::fromUtf8(title);
        const QByteArray pid = m_x.property(window, m_x.atom("_NET_WM_PID"));
        if (pid.size() >= qsizetype(sizeof(uint32_t)))
            focused.pid = *reinterpret_cast<const uint32_t *>(pid.constData());
        if (focused.appId.isEmpty() && focused.title.isEmpty())
            return std::nullopt;
        return focused;
    }

    Identity identity() const override { return Identity::Full; }

private:
    X11Connection &m_x;
};

} // namespace

std::unique_ptr<WindowTracker> makeEwmhTracker(X11Connection &connection) {
    return std::make_unique<EwmhTracker>(connection);
}

} // namespace kivi::desktop
