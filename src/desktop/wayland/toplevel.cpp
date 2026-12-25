#include "desktop/wayland/toplevel.h"

#include <wlr-foreign-toplevel-management-unstable-v1-client.h>

#include <wayland-client.h>

#include <map>

namespace kivi::desktop {

namespace {

class ToplevelTracker : public WindowTracker {
public:
    ToplevelTracker(WaylandConnection &connection, zwlr_foreign_toplevel_manager_v1 *manager)
        : m_connection(connection), m_manager(manager) {
        static const zwlr_foreign_toplevel_manager_v1_listener listener{
            [](void *data, zwlr_foreign_toplevel_manager_v1 *, zwlr_foreign_toplevel_handle_v1 *handle) {
                static_cast<ToplevelTracker *>(data)->add(handle);
            },
            [](void *, zwlr_foreign_toplevel_manager_v1 *) {},
        };
        zwlr_foreign_toplevel_manager_v1_add_listener(manager, &listener, this);
        // One roundtrip announces the windows, the next describes them.
        m_connection.roundtrip();
        m_connection.roundtrip();
    }

    ~ToplevelTracker() override {
        for (auto &[handle, window] : m_windows)
            zwlr_foreign_toplevel_handle_v1_destroy(handle);
        zwlr_foreign_toplevel_manager_v1_destroy(m_manager);
        m_connection.flush();
    }

    std::optional<FocusedWindow> current() override {
        m_connection.roundtrip();
        for (const auto &[handle, window] : m_windows) {
            if (window.active)
                return window.info;
        }
        return std::nullopt;
    }

    Identity identity() const override { return Identity::NoPid; }

private:
    struct Window {
        ToplevelTracker *tracker;
        FocusedWindow info;
        bool active = false;
    };

    void add(zwlr_foreign_toplevel_handle_v1 *handle) {
        static const zwlr_foreign_toplevel_handle_v1_listener listener{
            [](void *data, zwlr_foreign_toplevel_handle_v1 *, const char *title) {
                static_cast<Window *>(data)->info.title = QString::fromUtf8(title);
            },
            [](void *data, zwlr_foreign_toplevel_handle_v1 *, const char *appId) {
                static_cast<Window *>(data)->info.appId = QString::fromUtf8(appId);
            },
            [](void *, zwlr_foreign_toplevel_handle_v1 *, wl_output *) {},
            [](void *, zwlr_foreign_toplevel_handle_v1 *, wl_output *) {},
            [](void *data, zwlr_foreign_toplevel_handle_v1 *, wl_array *states) {
                auto *window = static_cast<Window *>(data);
                window->active = false;
                const auto *state = static_cast<const uint32_t *>(states->data);
                for (size_t i = 0; i < states->size / sizeof(uint32_t); ++i)
                    window->active |= state[i] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED;
            },
            [](void *data, zwlr_foreign_toplevel_handle_v1 *) {
                emit static_cast<Window *>(data)->tracker->changed();
            },
            [](void *data, zwlr_foreign_toplevel_handle_v1 *handle) {
                auto *tracker = static_cast<Window *>(data)->tracker;
                zwlr_foreign_toplevel_handle_v1_destroy(handle);
                tracker->m_windows.erase(handle);
                emit tracker->changed();
            },
            [](void *, zwlr_foreign_toplevel_handle_v1 *, zwlr_foreign_toplevel_handle_v1 *) {},
        };
        Window &window = m_windows[handle];
        window.tracker = this;
        window.info.id = QString::number(++m_serial);
        zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, &window);
    }

    WaylandConnection &m_connection;
    zwlr_foreign_toplevel_manager_v1 *m_manager;
    std::map<zwlr_foreign_toplevel_handle_v1 *, Window> m_windows;
    quint64 m_serial = 0;
};

} // namespace

std::unique_ptr<WindowTracker> makeToplevelTracker(WaylandConnection &connection) {
    auto *manager = static_cast<zwlr_foreign_toplevel_manager_v1 *>(
        connection.bind(&zwlr_foreign_toplevel_manager_v1_interface, 3));
    if (!manager)
        return nullptr;
    return std::make_unique<ToplevelTracker>(connection, manager);
}

} // namespace kivi::desktop
