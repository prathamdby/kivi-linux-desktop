#include "desktop/pill/surface.h"

#include "desktop/wayland/connection.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QList>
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

struct X11Window {
    xcb_connection_t *connection = nullptr;
    xcb_window_t id = 0;
};

X11Window x11Window(QWindow *window) {
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || !window || !window->winId())
        return {};
    auto *x11 = app->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11)
        return {};
    return {x11->connection(), static_cast<xcb_window_t>(window->winId())};
}

void punchAndRaise(QWindow *window) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return;
    // The shape Qt sets before map does not survive mapping, so clicks hit the pill.
    xcb_shape_rectangles(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, x11.id, 0,
                         0, 0, nullptr);
    const uint32_t above = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(x11.connection, x11.id, XCB_CONFIG_WINDOW_STACK_MODE, &above);
    xcb_flush(x11.connection);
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

int circleInset(int row, int height, int radius) {
    if (radius <= 0 || row < 0 || row >= height)
        return 0;
    const int fromCap = row < radius ? radius - 1 - row : row - (height - radius);
    if (fromCap < 0)
        return 0;
    const int remain = radius * radius - fromCap * fromCap;
    if (remain <= 0)
        return radius;
    int span = 0;
    while ((span + 1) * (span + 1) <= remain)
        ++span;
    return radius - span;
}

QList<xcb_rectangle_t> capsuleRows(const QRect &capsule, int radius) {
    QList<xcb_rectangle_t> rows;
    const int curve = qBound(0, radius, qMin(capsule.width(), capsule.height()) / 2);
    rows.reserve(capsule.height());
    for (int row = 0; row < capsule.height(); ++row) {
        const int inset = circleInset(row, capsule.height(), curve);
        const int width = capsule.width() - inset * 2;
        if (width <= 0)
            continue;
        xcb_rectangle_t rect;
        rect.x = int16_t(capsule.x() + inset);
        rect.y = int16_t(capsule.y() + row);
        rect.width = uint16_t(width);
        rect.height = 1;
        rows.append(rect);
    }
    return rows;
}

xcb_atom_t compositorAtom(xcb_connection_t *connection, xcb_window_t window) {
    static xcb_atom_t cached = XCB_NONE;
    static bool ready = false;
    if (ready)
        return cached;
    xcb_query_tree_reply_t *tree = xcb_query_tree_reply(connection, xcb_query_tree(connection, window), nullptr);
    if (!tree)
        return XCB_NONE;
    const xcb_window_t root = tree->root;
    free(tree);
    int screen = 0;
    int index = 0;
    for (auto it = xcb_setup_roots_iterator(xcb_get_setup(connection)); it.rem; xcb_screen_next(&it), ++index) {
        if (it.data && it.data->root == root)
            screen = index;
    }
    const QByteArray name = QByteArrayLiteral("_NET_WM_CM_S") + QByteArray::number(screen);
    xcb_intern_atom_reply_t *atom =
        xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, uint16_t(name.size()), name.constData()),
                              nullptr);
    if (!atom)
        return XCB_NONE;
    cached = atom->atom;
    ready = true;
    free(atom);
    return cached;
}

bool compositorRunning(xcb_connection_t *connection, xcb_window_t window) {
    const xcb_atom_t atom = compositorAtom(connection, window);
    if (!atom)
        return false;
    xcb_get_selection_owner_reply_t *owner =
        xcb_get_selection_owner_reply(connection, xcb_get_selection_owner(connection, atom), nullptr);
    if (!owner)
        return false;
    const bool running = owner->owner != XCB_NONE;
    free(owner);
    return running;
}

void clearInput(xcb_connection_t *connection, xcb_window_t id) {
    xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, id, 0, 0, 0,
                         nullptr);
}

void setBounding(xcb_connection_t *connection, xcb_window_t id, const QList<xcb_rectangle_t> &rows) {
    // Zero rectangles is an empty region. Clearing the mask would show the whole window.
    xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED, id, 0, 0,
                         uint32_t(rows.size()), rows.isEmpty() ? nullptr : rows.constData());
}

// Without a compositor, clear pixels in the window paint black. The bounding
// shape follows the capsule, and is empty once the pill has faded out. A
// compositor blends the edges itself.
void clipWindow(QWindow *window, const QRect &rect, int radius, bool compositor, bool shown) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return;
    if (compositor) {
        xcb_shape_mask(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, x11.id, 0, 0, XCB_NONE);
    } else if (!shown || rect.isEmpty()) {
        setBounding(x11.connection, x11.id, {});
    } else {
        const qreal scale = window->devicePixelRatio();
        const QRect device(qRound(rect.x() * scale), qRound(rect.y() * scale), qRound(rect.width() * scale),
                           qRound(rect.height() * scale));
        setBounding(x11.connection, x11.id, capsuleRows(device, qRound(radius * scale)));
    }
    clearInput(x11.connection, x11.id);
    xcb_flush(x11.connection);
}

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
        const int y = top ? area.y() + margins.top() : area.y() + area.height() - margins.bottom() - size.height();
        m_window->setPosition(area.x() + margins.left(), y);
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
        punchAndRaise(m_window);
        apply(true);
        QTimer::singleShot(0, m_window, [this, window = m_window] {
            if (!window)
                return;
            punchAndRaise(window);
            apply(true);
        });
    }

    void setCapsule(const QRect &rect, int radius, bool shown) override {
        if (m_hasCapsule && rect == m_rect && radius == m_radius && shown == m_shown)
            return;
        m_rect = rect;
        m_radius = radius;
        m_shown = shown;
        m_hasCapsule = true;
        apply(false);
    }

private:
    void apply(bool mappedAgain) {
        if (!m_hasCapsule || !m_window || !m_window->winId())
            return;
        if (m_shown && m_rect.isEmpty())
            return;
        const X11Window x11 = x11Window(m_window);
        if (!x11.connection)
            return;
        const bool compositor = compositorRunning(x11.connection, x11.id);
        if (!mappedAgain && m_applied && m_appliedRect == m_rect && m_appliedRadius == m_radius
            && m_shown == m_appliedShown && m_compositor == compositor)
            return;
        clipWindow(m_window, m_rect, m_radius, compositor, m_shown);
        m_appliedRect = m_rect;
        m_appliedRadius = m_radius;
        m_appliedShown = m_shown;
        m_compositor = compositor;
        m_applied = true;
    }

    QPointer<QWindow> m_window;
    QRect m_rect;
    QRect m_appliedRect;
    int m_radius = 0;
    int m_appliedRadius = 0;
    bool m_shown = true;
    bool m_appliedShown = true;
    bool m_hasCapsule = false;
    bool m_applied = false;
    bool m_compositor = false;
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
