#pragma once

#include "desktop/backends.h"

namespace kivi::desktop {

class WaylandConnection;

// The RemoteDesktop portal, for compositors without a virtual keyboard (KWin,
// Mutter). One session carries the keys and, where asked for, the clipboard.
struct PortalBackends {
    std::unique_ptr<KeySender> keys;      // null without the portal
    std::unique_ptr<Clipboard> clipboard; // null without the Clipboard portal
};

PortalBackends makePortalBackends(WaylandConnection &connection, bool wantClipboard);

} // namespace kivi::desktop
