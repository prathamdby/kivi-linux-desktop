#pragma once

#include "desktop/a11y/budget.h"

#include "core/screen.h"
#include "core/types.h"

#include <optional>

namespace kivi::desktop {

struct Target {
    Ref app;
    Ref frame;
    QString appName;
    QString title;
    QString bundleId;
    qint64 pid = 0;
    bool found = false;
    // The app is the one in front, but none of its windows has the title asked
    // about: only whether it holds a password field can still be told.
    bool titleMissed = false;
};

Target resolve(Budget &budget, const std::optional<FocusedWindow> &window);
Target activeTarget(Budget &budget);
Kivi::SensitiveFocus probe(Budget &budget, const Target &target);
Kivi::ScreenContext readScreen(Budget &budget, const Target &target);

} // namespace kivi::desktop
