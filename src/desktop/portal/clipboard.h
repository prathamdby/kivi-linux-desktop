#pragma once

#include "desktop/backends.h"

#include <memory>

namespace kivi::desktop::portal {

class Session;

// The clipboard through the RemoteDesktop session, where the desktop has no
// protocol of its own for it.
std::unique_ptr<Clipboard> makeClipboard(std::shared_ptr<Session> session);

} // namespace kivi::desktop::portal
