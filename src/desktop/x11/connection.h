#pragma once

#include <QHash>
#include <QObject>
#include <QSocketNotifier>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

#include <xcb/xcb.h>

namespace kivi::desktop {

// Kivi's own connection to the X server, served by the thread that opened it.
class X11Connection : public QObject {
    Q_OBJECT
public:
    using Handler = std::function<void(const xcb_generic_event_t *)>;

    // Nothing when no server answers.
    static std::unique_ptr<X11Connection> open();
    ~X11Connection() override;

    xcb_connection_t *get() const { return m_connection; }
    xcb_window_t root() const { return m_screen->root; }
    xcb_atom_t atom(const QByteArray &name);
    QByteArray atomName(xcb_atom_t atom);
    // A window that is never shown, for owning and receiving things.
    xcb_window_t createWindow();
    // Every handler sees every event and picks its own.
    void listen(Handler handler);
    // Dropped when context is destroyed, so a dead owner is never called.
    void listen(QObject *context, Handler handler);
    // Asks for events of a window without dropping those already asked for.
    void select(xcb_window_t window, uint32_t events);
    QByteArray property(xcb_window_t window, xcb_atom_t property, xcb_atom_t *type = nullptr, bool take = false);
    xcb_timestamp_t lastTime() const { return m_time; }
    void flush() { xcb_flush(m_connection); }
    void sync();
    void dispatch();

private:
    struct Listener {
        QObject *context = nullptr;
        Handler handler;
    };

    X11Connection(xcb_connection_t *connection, xcb_screen_t *screen);
    void drop(QObject *context);

    xcb_connection_t *m_connection;
    xcb_screen_t *m_screen;
    QHash<QByteArray, xcb_atom_t> m_atoms;
    std::vector<Listener> m_handlers;
    std::unique_ptr<QSocketNotifier> m_readable;
    xcb_timestamp_t m_time = XCB_CURRENT_TIME;
    bool m_dispatching = false;
};

} // namespace kivi::desktop
