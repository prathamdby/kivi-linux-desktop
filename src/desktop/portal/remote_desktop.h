#pragma once

#include "core/timings.h"
#include "desktop/backends.h"

#include <functional>

namespace kivi::desktop {

// The RemoteDesktop portal, for compositors without a virtual keyboard (KWin,
// Mutter). One session carries the keys and, where asked for, the clipboard.
struct PortalBackends {
    std::unique_ptr<KeySender> keys;      // null without the portal
    std::unique_ptr<Clipboard> clipboard; // null without the Clipboard portal
};

struct PortalTimings {
    int dialog = Kivi::kTimings.desktop.portalDialog; // how long the person has to answer
    int idle = Kivi::kTimings.desktop.portalIdle;     // an unused session closes after this
    int silentStart = Kivi::kTimings.desktop.portalSilentStart;
    int focusSettle = Kivi::kTimings.desktop.portalFocusSettle;
};

// `keymap` answers the compositor's keymap as it is at that moment.
PortalBackends makePortalBackends(std::function<QByteArray()> keymap, bool wantClipboard, PortalTimings timings = {});

} // namespace kivi::desktop
