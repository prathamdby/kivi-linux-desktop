#include "desktop/x11/connection.h"

#include <QAbstractEventDispatcher>
#include <QPointer>

#include <algorithm>
#include <cstdlib>

namespace kivi::desktop {

std::unique_ptr<X11Connection> X11Connection::open() {
    int screenNumber = 0;
    xcb_connection_t *connection = xcb_connect(nullptr, &screenNumber);
    if (xcb_connection_has_error(connection)) {
        xcb_disconnect(connection);
        return nullptr;
    }
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(connection));
    for (int i = 0; i < screenNumber && screens.rem > 1; ++i)
        xcb_screen_next(&screens);
    return std::unique_ptr<X11Connection>(new X11Connection(connection, screens.data));
}

X11Connection::X11Connection(xcb_connection_t *connection, xcb_screen_t *screen)
    : m_connection(connection), m_screen(screen) {
    m_readable = std::make_unique<QSocketNotifier>(xcb_get_file_descriptor(connection), QSocketNotifier::Read);
    connect(m_readable.get(), &QSocketNotifier::activated, this, &X11Connection::dispatch);
    // A reply that was waited for may have queued events behind it.
    if (auto *dispatcher = QAbstractEventDispatcher::instance())
        connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock, this, &X11Connection::dispatch);
}

X11Connection::~X11Connection() {
    m_readable.reset();
    xcb_disconnect(m_connection);
}

void X11Connection::listen(Handler handler) { m_handlers.push_back({nullptr, std::move(handler)}); }

void X11Connection::listen(QObject *context, Handler handler) {
    if (!context || context == this) {
        listen(std::move(handler));
        return;
    }
    m_handlers.push_back({context, std::move(handler)});
    connect(context, &QObject::destroyed, this, [this, context] { drop(context); });
}

void X11Connection::drop(QObject *context) {
    const auto gone = [context](const Listener &listener) { return listener.context == context; };
    m_handlers.erase(std::remove_if(m_handlers.begin(), m_handlers.end(), gone), m_handlers.end());
}

void X11Connection::dispatch() {
    // Handlers serve events themselves while waiting; they read the queue then.
    const QPointer<X11Connection> self(this);
    while (self) {
        xcb_generic_event_t *event = xcb_poll_for_event(m_connection);
        if (!event)
            break;
        const uint8_t type = event->response_type & 0x7f;
        if (type == XCB_PROPERTY_NOTIFY)
            m_time = reinterpret_cast<xcb_property_notify_event_t *>(event)->time;
        else if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE)
            m_time = reinterpret_cast<xcb_key_press_event_t *>(event)->time;
        std::vector<Handler> handlers;
        handlers.reserve(m_handlers.size());
        for (const Listener &listener : m_handlers)
            handlers.push_back(listener.handler);
        for (const Handler &handler : handlers) {
            handler(event);
            if (!self)
                break;
        }
        std::free(event);
    }
    if (!self)
        return;
    xcb_flush(m_connection);
    if (xcb_connection_has_error(m_connection))
        m_readable->setEnabled(false);
}

xcb_atom_t X11Connection::atom(const QByteArray &name) {
    const auto cached = m_atoms.constFind(name);
    if (cached != m_atoms.constEnd())
        return *cached;
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
        m_connection, xcb_intern_atom(m_connection, 0, uint16_t(name.size()), name.constData()), nullptr);
    const xcb_atom_t atom = reply ? reply->atom : xcb_atom_t(XCB_ATOM_NONE);
    std::free(reply);
    m_atoms.insert(name, atom);
    return atom;
}

QByteArray X11Connection::atomName(xcb_atom_t atom) {
    xcb_get_atom_name_reply_t *reply =
        xcb_get_atom_name_reply(m_connection, xcb_get_atom_name(m_connection, atom), nullptr);
    if (!reply)
        return QByteArray();
    const QByteArray name(xcb_get_atom_name_name(reply), xcb_get_atom_name_name_length(reply));
    std::free(reply);
    return name;
}

xcb_window_t X11Connection::createWindow() {
    const xcb_window_t window = xcb_generate_id(m_connection);
    const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(m_connection, XCB_COPY_FROM_PARENT, window, m_screen->root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
    xcb_flush(m_connection);
    return window;
}

void X11Connection::select(xcb_window_t window, uint32_t events) {
    xcb_get_window_attributes_reply_t *reply = xcb_get_window_attributes_reply(
        m_connection, xcb_get_window_attributes(m_connection, window), nullptr);
    if (reply)
        events |= reply->your_event_mask;
    std::free(reply);
    xcb_change_window_attributes(m_connection, window, XCB_CW_EVENT_MASK, &events);
}

QByteArray X11Connection::property(xcb_window_t window, xcb_atom_t property, xcb_atom_t *type, bool take) {
    QByteArray value;
    uint32_t offset = 0;
    for (;;) {
        xcb_get_property_reply_t *reply = xcb_get_property_reply(
            m_connection,
            xcb_get_property(m_connection, 0, window, property, XCB_GET_PROPERTY_TYPE_ANY, offset, 1 << 18),
            nullptr);
        if (!reply)
            break;
        if (type)
            *type = reply->type;
        const int length = xcb_get_property_value_length(reply);
        value.append(static_cast<const char *>(xcb_get_property_value(reply)), length);
        // An empty chunk would never move the offset on.
        const bool more = reply->bytes_after > 0 && length > 0;
        std::free(reply);
        if (!more)
            break;
        offset += uint32_t(length / 4);
    }
    if (take)
        xcb_delete_property(m_connection, window, property);
    return value;
}

void X11Connection::sync() {
    std::free(xcb_get_input_focus_reply(m_connection, xcb_get_input_focus(m_connection), nullptr));
}

} // namespace kivi::desktop
