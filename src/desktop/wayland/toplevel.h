#pragma once

#include "desktop/backends.h"
#include "desktop/wayland/connection.h"

namespace kivi::desktop {

// The focused window through wlr-foreign-toplevel-management, which has no
// process id. Null when the compositor does not offer it.
std::unique_ptr<WindowTracker> makeToplevelTracker(WaylandConnection &connection);

} // namespace kivi::desktop
