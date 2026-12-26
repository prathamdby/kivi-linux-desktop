#include "desktop/compositor/compositor.h"

#include "core/timings.h"
#include "desktop/x11/connection.h"

#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

#include <cstdlib>

namespace kivi::desktop {

namespace {

QString screenHolding(const QPoint &point) {
    for (QScreen *screen : QGuiApplication::screens()) {
        if (screen && screen->geometry().contains(point))
            return screen->name();
    }
    return {};
}

class X11Compositor : public Compositor {
public:
    X11Compositor() {
        m_retry.setSingleShot(true);
        m_retry.setInterval(Kivi::kTimings.ui.themeReconnect);
        connect(&m_retry, &QTimer::timeout, this, [this] {
            m_retry.setInterval(qMin(m_retry.interval() * 2, Kivi::kTimings.ui.themeReconnectMax));
            open();
        });
        open();
    }

    QString focusedOutput() override { return m_output; }
    int cornerRadius() override { return 0; }

private:
    void open() {
        m_x = X11Connection::open();
        if (!m_x) {
            if (!m_retry.isActive())
                m_retry.start();
            return;
        }
        m_retry.stop();
        m_retry.setInterval(Kivi::kTimings.ui.themeReconnect);
        m_activeWindow = m_x->atom("_NET_ACTIVE_WINDOW");
        m_x->select(m_x->root(), XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
        m_x->listen([this](const xcb_generic_event_t *event) { onEvent(event); });
        m_x->flush();
        refresh();
    }

    void onEvent(const xcb_generic_event_t *event) {
        const uint8_t type = event->response_type & 0x7f;
        if (type == XCB_PROPERTY_NOTIFY) {
            const auto *notify = reinterpret_cast<const xcb_property_notify_event_t *>(event);
            if (notify->atom == m_activeWindow)
                refresh();
        } else if (type == XCB_CONFIGURE_NOTIFY) {
            refresh();
        }
    }

    void refresh() {
        if (!m_x)
            return;
        const QByteArray active = m_x->property(m_x->root(), m_activeWindow);
        if (active.size() < qsizetype(sizeof(xcb_window_t))) {
            setOutput({});
            return;
        }
        const xcb_window_t window = *reinterpret_cast<const xcb_window_t *>(active.constData());
        if (window == XCB_WINDOW_NONE) {
            setOutput({});
            return;
        }
        xcb_connection_t *connection = m_x->get();
        xcb_get_geometry_reply_t *geometry =
            xcb_get_geometry_reply(connection, xcb_get_geometry(connection, window), nullptr);
        xcb_translate_coordinates_reply_t *translated = xcb_translate_coordinates_reply(
            connection, xcb_translate_coordinates(connection, window, m_x->root(), 0, 0), nullptr);
        if (!geometry || !translated) {
            std::free(geometry);
            std::free(translated);
            return;
        }
        const QPoint center(translated->dst_x + geometry->width / 2, translated->dst_y + geometry->height / 2);
        std::free(geometry);
        std::free(translated);
        setOutput(screenHolding(center));
    }

    void setOutput(const QString &name) {
        if (name == m_output)
            return;
        m_output = name;
        emit focusedOutputChanged();
    }

    std::unique_ptr<X11Connection> m_x;
    QTimer m_retry;
    xcb_atom_t m_activeWindow = XCB_ATOM_NONE;
    QString m_output;
};

} // namespace

std::unique_ptr<Compositor> makeX11Compositor() {
    return std::make_unique<X11Compositor>();
}

} // namespace kivi::desktop
