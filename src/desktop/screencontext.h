#pragma once

#include "core/screen.h"
#include "core/timings.h"

#include <QString>

// Linux screen context mirrors Kivi's Windows accessibility capture. The
// service receives the focused field, cursor context, and a bounded
// accessibility-tree walk for the active app in the end_of_speech frame.
namespace Kivi {

struct ScreenTarget {
    qint64 pid = 0;
    QString appClass;
    QString appName;
    QString windowTitle;
};

// Captures AT-SPI2 context for one app window within a bounded budget.
ScreenContext captureScreenContext(const ScreenTarget &target, int budgetMs = Kivi::kTimings.desktop.screenContext);

// Reads the focused field's selected text through AT-SPI2, if any.
QString captureSelectedText(const ScreenTarget &target, int budgetMs = Kivi::kTimings.desktop.selectedText, bool *sensitive = nullptr);

// Lightweight AT-SPI2 check for a focused password or secure role. Does not
// read node text, extents, or the full accessibility tree.
SensitiveFocus probeSensitiveFocus(const ScreenTarget &target, int budgetMs = Kivi::kTimings.desktop.sensitiveFocus);

// Maps an AT-SPI role name to the AX role names Kivi sends.
QString atspiRoleToAx(const QString &role);

} // namespace Kivi
