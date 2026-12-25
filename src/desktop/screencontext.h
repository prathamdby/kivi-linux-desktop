#pragma once

#include "core/timings.h"

#include <QJsonObject>
#include <QList>
#include <QString>

// Linux screen context mirrors Kivi's Windows accessibility capture. The
// service receives the focused field, cursor context, and a bounded
// accessibility-tree walk for the active app in the end_of_speech frame.
namespace Kivi {

struct ScreenFrame {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

struct FocusedField {
    qint64 appPid = 0;
    QString appBundleId;
    QString appLocalizedName;
    QString role;
    QString subrole;
    QString title;
    QString value;
    QString description;
    QString identifier;
};

struct CursorContext {
    QString textBefore;
    QString textAfter;
};

struct ScreenNode {
    QString bundleId;
    QString appName;
    QString role;
    QString subrole;
    QString title;
    QString value;
    QString description;
    QString identifier;
    ScreenFrame frame;
    bool hasFrame = false;
    bool hasIsFocused = false;
    bool isFocused = false;
    bool hasIsSelected = false;
    bool isSelected = false;
    int depth = 0;
    bool usedVisibleChildren = false;
};

struct ScreenContext {
    FocusedField focusedField;
    bool hasFocusedField = false;
    CursorContext cursorContext;
    bool hasCursorContext = false;
    QString selectedText;
    bool sensitiveFocus = false;
    QList<ScreenNode> screenNodes;
};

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

// Result of the focused-role safety probe. Unknown means the probe could not
// verify a focused accessible field within its budget.
enum class SensitiveFocus { Unknown, Clear, Sensitive };

// Lightweight AT-SPI2 check for a focused password or secure role. Does not
// read node text, extents, or the full accessibility tree.
SensitiveFocus probeSensitiveFocus(const ScreenTarget &target, int budgetMs = Kivi::kTimings.desktop.sensitiveFocus);

// Serializes only the fields present in the context, matching Kivi's
// end_of_speech wire shape.
QJsonObject screenContextJson(const ScreenContext &context);

// Maps an AT-SPI role name to the AX role names Kivi sends.
QString atspiRoleToAx(const QString &role);

} // namespace Kivi
