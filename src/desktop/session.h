#pragma once

#include <QString>

// What kind of desktop this process is running under.
namespace kivi::desktop {

struct Session {
    bool wayland = false;
    bool x11 = false;        // an X server, XWayland included
    QString hyprland;        // HYPRLAND_INSTANCE_SIGNATURE
    QString swaySocket;      // SWAYSOCK
    QString desktop;         // XDG_CURRENT_DESKTOP, lower case
    bool gnome() const { return desktop.contains(QLatin1String("gnome")); }
    bool kde() const { return desktop.contains(QLatin1String("kde")); }
};

inline Session currentSession() {
    Session session;
    session.wayland = !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
    session.x11 = !qEnvironmentVariableIsEmpty("DISPLAY");
    session.hyprland = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    session.swaySocket = qEnvironmentVariable("SWAYSOCK");
    session.desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
    return session;
}

} // namespace kivi::desktop
