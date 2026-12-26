#pragma once

#include "desktop/backends.h"
#include "desktop/wayland/connection.h"

namespace kivi::desktop {

// The clipboard through ext-data-control, or wlr-data-control where that is
// what the compositor has. Null when it offers neither.
std::unique_ptr<Clipboard> makeDataControlClipboard(WaylandConnection &connection);

} // namespace kivi::desktop
