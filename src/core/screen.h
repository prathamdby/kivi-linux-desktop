#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

// What the desktop layer reads off the screen and the take layer sends.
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

// Result of the focused-role safety probe. Unknown means the probe could not
// verify a focused accessible field within its budget.
enum class SensitiveFocus { Unknown, Clear, Sensitive };

// Serializes only the fields present in the context, matching Kivi's
// end_of_speech wire shape.
QJsonObject screenContextJson(const ScreenContext &context);

} // namespace Kivi
