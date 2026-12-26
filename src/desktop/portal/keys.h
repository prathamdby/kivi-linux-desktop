#pragma once

#include "desktop/backends.h"

#include <functional>
#include <memory>

namespace kivi::desktop::portal {

class Session;

// Keys through the RemoteDesktop session, as keycodes from the compositor's keymap.
std::unique_ptr<KeySender> makeKeys(std::shared_ptr<Session> session, std::function<QByteArray()> keymap);

} // namespace kivi::desktop::portal
