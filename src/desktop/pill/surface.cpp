#include "desktop/pill/surface.h"

#include "desktop/wayland/connection.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QSocketNotifier>
#include <QTimer>
#include <QWindow>

#include <LayerShellQt/Window>

#include <QtGui/qguiapplication_platform.h>

#include <xcb/shape.h>
#include <xcb/xcb.h>

#include <cstdlib>

namespace kivi::desktop {
namespace {

bool namesGnome(const QByteArray &value) {
    for (const QByteArray &part : value.toLower().split(':')) {
        if (part.startsWith("gnome"))
            return true;
    }
    return false;
}

bool gnomeSession() {
    return namesGnome(qgetenv("XDG_CURRENT_DESKTOP")) || namesGnome(qgetenv("XDG_SESSION_DESKTOP"));
}

void punchAndRaise(QWindow *window) {
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || !window)
        return;
    auto *x11 = app->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11 || !window->winId())
        return;
    xcb_connection_t *connection = x11->connection();
    const auto id = static_cast<xcb_window_t>(window->winId());
    // The shape Qt sets before map does not survive mapping, so clicks hit the pill.
    xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, id, 0, 0,
                         0, nullptr);
    const uint32_t above = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(connection, id, XCB_CONFIG_WINDOW_STACK_MODE, &above);
    xcb_flush(connection);
}

bool isTopmost(xcb_connection_t *connection, xcb_window_t root, xcb_window_t window) {
    xcb_query_tree_reply_t *reply = xcb_query_tree_reply(connection, xcb_query_tree(connection, root), nullptr);
    if (!reply)
        return false;
    xcb_window_t *children = xcb_query_tree_children(reply);
    const int count = xcb_query_tree_children_length(reply);
    const bool top = count > 0 && children[count - 1] == window;
    free(reply);
    return top;
}

// The window manager raises a focused or fullscreen window above a plain
// override-redirect window. Raise again when that happens.
class X11Guard : public QObject {
public:
    explicit X11Guard(QWindow *window) : QObject(window), m_window(window) {
        m_watch = xcb_connect(nullptr, nullptr);
        if (!m_watch || xcb_connection_has_error(m_watch))
            return;
        const xcb_setup_t *setup = xcb_get_setup(m_watch);
        xcb_screen_t *screen = xcb_setup_roots_iterator(setup).data;
        if (!screen)
            return;
        m_root = screen->root;
        const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
        xcb_change_window_attributes(m_watch, m_root, XCB_CW_EVENT_MASK, &mask);
        xcb_flush(m_watch);
        m_notifier = new QSocketNotifier(xcb_get_file_descriptor(m_watch), QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this] { restack(); });
    }

    ~X11Guard() override {
        if (m_notifier)
            m_notifier->setEnabled(false);
        if (m_watch)
            xcb_disconnect(m_watch);
    }

private:
    void restack() {
        if (!m_watch || !m_window)
            return;
        xcb_generic_event_t *event = nullptr;
        while ((event = xcb_poll_for_event(m_watch)))
            free(event);
        if (!m_window->winId() || isTopmost(m_watch, m_root, static_cast<xcb_window_t>(m_window->winId())))
            return;
        punchAndRaise(m_window);
    }

    QPointer<QWindow> m_window;
    xcb_connection_t *m_watch = nullptr;
    xcb_window_t m_root = 0;
    QSocketNotifier *m_notifier = nullptr;
};

class X11PillSurface : public PillSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus
                         | Qt::WindowTransparentForInput | Qt::X11BypassWindowManagerHint);
        new X11Guard(window);
        return true;
    }

    void place(QScreen *screen, bool top, const QSize &size, const QMargins &margins) override {
        if (!m_window || !screen)
            return;
        m_window->setScreen(screen);
        m_window->resize(size);
        const QRect area = screen->geometry();
        const int y = top ? area.y() + margins.top()
                          : area.y() + area.height() - margins.bottom() - size.height();
        m_window->setPosition(area.x() + margins.left(), y);
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
        punchAndRaise(m_window);
        QTimer::singleShot(0, m_window, [window = m_window] {
            if (window)
                punchAndRaise(window);
        });
    }

private:
    QPointer<QWindow> m_window;
};

class LayerPillSurface : public PillSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus
                         | Qt::WindowTransparentForInput);
        m_layer = LayerShellQt::Window::get(window);
        if (!m_layer)
            return false;
        m_layer->setLayer(LayerShellQt::Window::LayerOverlay);
        m_layer->setScope(QStringLiteral("kivi-pill"));
        m_layer->setExclusiveZone(0);
        m_layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        m_layer->setActivateOnShow(false);
        m_layer->setCloseOnDismissed(false);
        return true;
    }

    void place(QScreen *screen, bool top, const QSize &size, const QMargins &margins) override {
        if (!m_window || !m_layer || !screen)
            return;
        m_window->setScreen(screen);
        m_window->resize(size);
        m_layer->setDesiredSize(size);
        m_layer->setScreen(screen);
        LayerShellQt::Window::Anchors anchors;
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(top ? LayerShellQt::Window::AnchorTop : LayerShellQt::Window::AnchorBottom);
        m_layer->setAnchors(anchors);
        m_layer->setMargins(margins);
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
    }

private:
    QPointer<QWindow> m_window;
    QPointer<LayerShellQt::Window> m_layer;
};

bool waylandPlatform() {
    return QGuiApplication::platformName().contains(QLatin1String("wayland"), Qt::CaseInsensitive);
}

bool x11Platform() {
    const QString name = QGuiApplication::platformName();
    return name == QLatin1String("xcb") || name == QLatin1String("x11");
}

} // namespace

void preparePillPlatform() {
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    if (!platform.isEmpty() && !platform.startsWith("wayland"))
        return;
    // A GNOME Wayland window takes focus and sits under the app. XWayland does not.
    if (qgetenv("WAYLAND_DISPLAY").isEmpty() || qgetenv("DISPLAY").isEmpty() || !gnomeSession())
        return;
    qputenv("QT_QPA_PLATFORM", "xcb");
}

std::unique_ptr<PillSurface> makePillSurface() {
    if (waylandPlatform()) {
        const auto connection = WaylandConnection::open();
        if (!connection || !connection->has("zwlr_layer_shell_v1"))
            return nullptr;
        return std::make_unique<LayerPillSurface>();
    }
    if (x11Platform())
        return std::make_unique<X11PillSurface>();
    return nullptr;
}

} // namespace kivi::desktop
