#pragma once

#include <QHash>
#include <QObject>
#include <QPair>
#include <QSocketNotifier>

#include <memory>

struct wl_display;
struct wl_interface;
struct wl_keyboard;
struct wl_registry;
struct wl_seat;

namespace kivi::desktop {

// Kivi's own connection to the compositor, served by the thread that opened it.
class WaylandConnection : public QObject {
    Q_OBJECT
public:
    // Nothing when no compositor answers.
    static std::unique_ptr<WaylandConnection> open();
    ~WaylandConnection() override;

    wl_display *display() const { return m_display; }
    wl_seat *seat() const { return m_seat; }
    bool has(const char *interface) const { return m_globals.contains(QByteArray(interface)); }
    // Binds a global at the highest version both sides know, or returns null.
    void *bind(const wl_interface *interface, uint32_t version);
    void flush();
    void roundtrip();
    // The compositor's keyboard layouts as XKB text, empty when it sends none.
    QByteArray keymap();

private:
    explicit WaylandConnection(wl_display *display);
    void dispatch();

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    wl_keyboard *m_keyboard = nullptr;
    bool m_hasKeyboard = false;
    QHash<QByteArray, QPair<uint32_t, uint32_t>> m_globals;
    QByteArray m_keymap;
    std::unique_ptr<QSocketNotifier> m_readable;
};

} // namespace kivi::desktop
