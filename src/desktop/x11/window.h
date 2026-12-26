#pragma once

#include "desktop/backends.h"
#include "desktop/x11/connection.h"

namespace kivi::desktop {

// The focused window as an EWMH window manager names it.
std::unique_ptr<WindowTracker> makeEwmhTracker(X11Connection &connection);

} // namespace kivi::desktop
