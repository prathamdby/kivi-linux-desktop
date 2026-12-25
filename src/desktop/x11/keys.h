#pragma once

#include "desktop/backends.h"
#include "desktop/x11/connection.h"

namespace kivi::desktop {

// Keys through XTEST, named by what they type.
std::unique_ptr<KeySender> makeXtestKeys(X11Connection &connection);

} // namespace kivi::desktop
