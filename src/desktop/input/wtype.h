#pragma once

#include "desktop/backends.h"

namespace kivi::desktop {

// Keys through the Wayland virtual keyboard protocol, with wtype.
std::unique_ptr<KeySender> makeWtypeKeys();

// The wtype arguments for one key, with modifiers.
QStringList wtypeArguments(const QStringList &modifiers, const QString &key, int evdevCode);

} // namespace kivi::desktop
