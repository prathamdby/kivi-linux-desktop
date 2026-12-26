#pragma once

#include "core/types.h"

#include <QJsonObject>

namespace kivi::account {

// What to tell the person when a privacy change did not save. `status` is 0 when
// no answer came.
Message privacySaveError(int status, const QJsonObject &body, bool offline);

// False where the desktop can't say.
bool deviceIsOffline();

} // namespace kivi::account
