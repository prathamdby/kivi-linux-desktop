#pragma once

#include "desktop/backends.h"

#include <memory>

namespace kivi::desktop {

class WaylandConnection;

namespace portal {

class Session;

// Keys through the RemoteDesktop session, as keycodes from the compositor's keymap.
std::unique_ptr<KeySender> makeKeys(std::shared_ptr<Session> session, WaylandConnection &connection);

} // namespace portal
} // namespace kivi::desktop
