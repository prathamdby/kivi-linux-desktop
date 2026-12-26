#pragma once

#include "core/ports.h"

// Rules about which windows Kivi may type into.
namespace kivi::desktop {

// Kivi's reverse-DNS app id, which portals and compositors know it by.
inline constexpr char kAppId[] = "io.github.prathamdby.kivi";

bool isTerminalApp(const QString &appId);
bool isKiviApp(const QString &appId);

// Password managers, lock and credential prompts, remote sessions and similar
// targets where a synthetic paste is never safe.
bool isSensitiveWindow(const FocusedWindow &window);

// The same app, as far as the two descriptions can tell.
bool isSameApp(const FocusedWindow &expected, const FocusedWindow &current);
// The same app, and the same window where both say which.
bool isStillFocused(const FocusedWindow &expected, const FocusedWindow &current);
// The same window: id, process and app id all known and equal.
bool isSameWindow(const FocusedWindow &expected, const FocusedWindow &current);
// The same window showing the same title.
bool isSameView(const FocusedWindow &expected, const FocusedWindow &current);
// Whether a window can be recognised again well enough to press Enter in it.
bool isVerifiable(const FocusedWindow &window);

} // namespace kivi::desktop
