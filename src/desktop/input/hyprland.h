#pragma once

#include "desktop/backends.h"

#include <memory>

namespace kivi::desktop {

// Keys through Hyprland's send_shortcut dispatcher, which puts its own
// modifiers in place of the held ones; a virtual keyboard's chord would be
// joined by them. `fallback` types where the dispatcher refuses.
std::unique_ptr<KeySender> makeHyprlandKeys(std::unique_ptr<KeySender> fallback);

} // namespace kivi::desktop
