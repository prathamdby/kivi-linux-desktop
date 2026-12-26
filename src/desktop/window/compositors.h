#pragma once

#include "desktop/backends.h"

#include <QJsonObject>

// Trackers that ask a compositor or desktop shell.
namespace kivi::desktop {

// Hyprland, through hyprctl.
std::unique_ptr<WindowTracker> makeHyprlandTracker();
std::optional<FocusedWindow> parseHyprlandWindow(const QJsonObject &object);

// Sway, through its IPC socket.
std::unique_ptr<WindowTracker> makeSwayTracker(const QString &socket);
std::optional<FocusedWindow> focusedInSwayTree(const QJsonObject &tree);

// KWin, through a script that reports back over D-Bus. Null when KWin refuses it.
std::unique_ptr<WindowTracker> makeKWinTracker();

// GNOME, through Kivi's Shell extension. Null when it is not running.
std::unique_ptr<WindowTracker> makeGnomeTracker();

// Whatever accessibility reports as active: the app and title only.
std::unique_ptr<WindowTracker> makeAccessibilityTracker(AccessibilityReader &reader);

} // namespace kivi::desktop
