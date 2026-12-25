#include "desktop/wayland/connection.h"

#include <QAbstractEventDispatcher>
#include <QThread>

#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace kivi::desktop {

std::unique_ptr<WaylandConnection> WaylandConnection::open() {
    wl_display *display = wl_display_connect(nullptr);
    if (!display)
        return nullptr;
    return std::unique_ptr<WaylandConnection>(new WaylandConnection(display));
}

WaylandConnection::WaylandConnection(wl_display *display) : m_display(display) {
    static const wl_registry_listener listener{
        [](void *data, wl_registry *, uint32_t name, const char *interface, uint32_t version) {
            static_cast<WaylandConnection *>(data)->m_globals.insert(interface, {name, version});
        },
        [](void *, wl_registry *, uint32_t) {},
    };
    m_registry = wl_display_get_registry(display);
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip(display);
    m_seat = static_cast<wl_seat *>(bind(&wl_seat_interface, 5));
    if (m_seat) {
        static const wl_seat_listener seat{
            [](void *data, wl_seat *, uint32_t capabilities) {
                static_cast<WaylandConnection *>(data)->m_hasKeyboard = capabilities & WL_SEAT_CAPABILITY_KEYBOARD;
            },
            [](void *, wl_seat *, const char *) {},
        };
        wl_seat_add_listener(m_seat, &seat, this);
    }

    m_readable = std::make_unique<QSocketNotifier>(wl_display_get_fd(display), QSocketNotifier::Read);
    connect(m_readable.get(), &QSocketNotifier::activated, this, &WaylandConnection::dispatch);
    // Events read during a roundtrip would otherwise wait for the next one.
    if (auto *dispatcher = QAbstractEventDispatcher::instance())
        connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock, this, [this] {
            wl_display_dispatch_pending(m_display);
            wl_display_flush(m_display);
        });
}

WaylandConnection::~WaylandConnection() {
    m_readable.reset();
    if (m_keyboard)
        wl_keyboard_destroy(m_keyboard);
    if (m_seat)
        wl_seat_destroy(m_seat);
    wl_registry_destroy(m_registry);
    wl_display_disconnect(m_display);
}

void *WaylandConnection::bind(const wl_interface *interface, uint32_t version) {
    const auto global = m_globals.constFind(interface->name);
    if (global == m_globals.constEnd())
        return nullptr;
    return wl_registry_bind(m_registry, global->first, interface, qMin(version, global->second));
}

void WaylandConnection::flush() {
    wl_display_flush(m_display);
}

void WaylandConnection::roundtrip() {
    wl_display_roundtrip(m_display);
}

void WaylandConnection::dispatch() {
    // After a protocol error the queue never drains, so stop at the first failure.
    bool preparing = true;
    while (preparing && wl_display_prepare_read(m_display) != 0)
        preparing = wl_display_dispatch_pending(m_display) >= 0;
    if (preparing) {
        wl_display_flush(m_display);
        wl_display_read_events(m_display);
        wl_display_dispatch_pending(m_display);
        wl_display_flush(m_display);
    }
    // A compositor that is gone leaves the socket readable for ever.
    if (wl_display_get_error(m_display))
        m_readable->setEnabled(false);
}

QByteArray WaylandConnection::keymap() {
    static const wl_keyboard_listener listener{
        [](void *data, wl_keyboard *, uint32_t format, int32_t fd, uint32_t size) {
            auto *self = static_cast<WaylandConnection *>(data);
            if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
                void *map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
                if (map != MAP_FAILED) {
                    self->m_keymap = QByteArray(static_cast<const char *>(map), qstrnlen(static_cast<const char *>(map), size));
                    munmap(map, size);
                }
            }
            close(fd);
        },
        [](void *, wl_keyboard *, uint32_t, wl_surface *, wl_array *) {},
        [](void *, wl_keyboard *, uint32_t, wl_surface *) {},
        [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) {},
        [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {},
        [](void *, wl_keyboard *, int32_t, int32_t) {},
    };
    if (!m_keyboard && m_seat)
        roundtrip(); // brings the seat's capabilities up to date
    // Asking a seat without a keyboard for one is a protocol error. The
    // compositor sends the keymap to a new keyboard, and again on change.
    if (!m_keyboard && m_seat && m_hasKeyboard) {
        m_keyboard = wl_seat_get_keyboard(m_seat);
        wl_keyboard_add_listener(m_keyboard, &listener, this);
        roundtrip();
    }
    return m_keymap;
}

} // namespace kivi::desktop
