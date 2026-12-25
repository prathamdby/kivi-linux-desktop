#pragma once

#include "desktop/backends.h"

namespace kivi::desktop {

// Reads the focused app through AT-SPI. Every call is bounded by its budget and
// answers "unknown" or nothing when accessibility is off or slow.
std::unique_ptr<AccessibilityReader> makeAtspiReader();

} // namespace kivi::desktop
