#pragma once

#include <QRect>
#include <QRegion>

#include <functional>

#include <xcb/xcb.h>

class QObject;
class QWindow;

namespace kivi::desktop {

struct X11Window {
    xcb_connection_t *connection = nullptr;
    xcb_window_t id = 0;
};

X11Window x11Window(QWindow *window);
void raiseX11Window(QWindow *window);
// `reapply` runs after a raise, so a restack does not wipe a shape the caller set.
void watchX11Stack(QWindow *window, QObject *owner, std::function<void()> reapply);
void applyX11Capsule(QWindow *window, const QRect &rect, int radius, bool shown);
// An empty region is no input rectangles: every click passes through.
void applyX11Input(QWindow *window, const QRegion &region);
bool x11CompositorRunning(QWindow *window);

} // namespace kivi::desktop
