#pragma once

#include "desktop/backends.h"
#include "desktop/x11/connection.h"

namespace kivi::desktop {

std::unique_ptr<Clipboard> makeX11Clipboard(X11Connection &connection);

} // namespace kivi::desktop
