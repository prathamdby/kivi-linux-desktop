#pragma once

#include "core/types.h"

namespace kivi::account {

// A shared dictionary word is read-only and is not forgotten. Empty when the forget may go ahead.
Message refuseReadOnlyForget(bool readOnly);

} // namespace kivi::account
