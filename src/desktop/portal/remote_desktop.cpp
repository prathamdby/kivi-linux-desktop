#include "desktop/portal/remote_desktop.h"

#include "desktop/portal/clipboard.h"
#include "desktop/portal/keys.h"
#include "desktop/portal/request.h"
#include "desktop/portal/session.h"

namespace kivi::desktop {

PortalBackends makePortalBackends(std::function<QByteArray()> keymap, bool wantClipboard, PortalTimings timings) {
    PortalBackends backends;
    const uint version = portal::version(QLatin1String(portal::kRemoteDesktop));
    if (version == 0)
        return backends;
    const bool clipboard = wantClipboard && portal::version(QLatin1String(portal::kClipboard)) > 0;
    auto session = std::make_shared<portal::Session>(clipboard, version, timings);
    backends.keys = portal::makeKeys(session, std::move(keymap));
    if (clipboard)
        backends.clipboard = portal::makeClipboard(session);
    return backends;
}

} // namespace kivi::desktop
