#include "desktop/pill/x11_host.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QList>
#include <QPointer>
#include <QSocketNotifier>
#include <QWindow>

#include <QtGui/qguiapplication_platform.h>

#include <xcb/shape.h>

#include <cstdlib>

namespace kivi::desktop {
namespace {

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
    X11Guard(QWindow *window, QObject *owner, std::function<void()> reapply)
        : QObject(owner), m_window(window), m_reapply(std::move(reapply)) {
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
        if (!m_watch || !m_window || !m_window->winId())
            return;
        xcb_generic_event_t *event = nullptr;
        while ((event = xcb_poll_for_event(m_watch)))
            free(event);
        if (isTopmost(m_watch, m_root, static_cast<xcb_window_t>(m_window->winId())))
            return;
        raiseX11Window(m_window);
        if (m_reapply)
            m_reapply();
    }

    QPointer<QWindow> m_window;
    std::function<void()> m_reapply;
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

void setBounding(xcb_connection_t *connection, xcb_window_t id, const QList<xcb_rectangle_t> &rows) {
    // Zero rectangles is an empty region. Clearing the mask would show the whole window.
    xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED, id, 0, 0,
                         uint32_t(rows.size()), rows.isEmpty() ? nullptr : rows.constData());
}

QRect deviceRect(const QRect &logical, qreal scale) {
    return QRect(qRound(logical.x() * scale), qRound(logical.y() * scale), qRound(logical.width() * scale),
                 qRound(logical.height() * scale));
}

} // namespace

X11Window x11Window(QWindow *window) {
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || !window || !window->winId())
        return {};
    auto *x11 = app->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11)
        return {};
    return {x11->connection(), static_cast<xcb_window_t>(window->winId())};
}

void raiseX11Window(QWindow *window) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return;
    const uint32_t above = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(x11.connection, x11.id, XCB_CONFIG_WINDOW_STACK_MODE, &above);
    xcb_flush(x11.connection);
}

void watchX11Stack(QWindow *window, QObject *owner, std::function<void()> reapply) {
    new X11Guard(window, owner, std::move(reapply));
}

void applyX11Capsule(QWindow *window, const QRect &rect, int radius, bool shown) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return;
    if (compositorRunning(x11.connection, x11.id)) {
        xcb_shape_mask(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, x11.id, 0, 0, XCB_NONE);
    } else if (!shown || rect.isEmpty()) {
        setBounding(x11.connection, x11.id, {});
    } else {
        const QRect device = deviceRect(rect, window->devicePixelRatio());
        setBounding(x11.connection, x11.id, capsuleRows(device, qRound(radius * window->devicePixelRatio())));
    }
    xcb_flush(x11.connection);
}

bool x11CompositorRunning(QWindow *window) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return false;
    return compositorRunning(x11.connection, x11.id);
}

void applyX11Input(QWindow *window, const QRegion &region) {
    const X11Window x11 = x11Window(window);
    if (!x11.connection)
        return;
    QList<xcb_rectangle_t> rows;
    if (!region.isEmpty()) {
        const qreal scale = window->devicePixelRatio();
        for (const QRect &logical : region) {
            const QRect device = deviceRect(logical, scale);
            if (device.width() <= 0 || device.height() <= 0)
                continue;
            xcb_rectangle_t rect;
            rect.x = int16_t(device.x());
            rect.y = int16_t(device.y());
            rect.width = uint16_t(device.width());
            rect.height = uint16_t(device.height());
            rows.append(rect);
        }
    }
    xcb_shape_rectangles(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, x11.id, 0,
                         0, uint32_t(rows.size()), rows.isEmpty() ? nullptr : rows.constData());
    xcb_flush(x11.connection);
}

} // namespace kivi::desktop
