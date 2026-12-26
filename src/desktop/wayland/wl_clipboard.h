#pragma once

#include "desktop/backends.h"

namespace kivi::desktop {

// The clipboard through wl-copy and wl-paste, for when no connection of Kivi's
// own is to be had. One format at a time, and no word of who reads it.
std::unique_ptr<Clipboard> makeWlClipboard();

} // namespace kivi::desktop
