#pragma once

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
ScreenContext captureScreenContext(const ScreenTarget &target, int budgetMs = 1800);

// Reads the focused field's selected text through AT-SPI2, if any.
QString captureSelectedText(const ScreenTarget &target, int budgetMs = 1500, bool *sensitive = nullptr);

// Reports whether the focused AT-SPI role is a password or secure field.
bool hasSensitiveFocus(const ScreenTarget &target, int budgetMs = 450);

// Serializes only the fields present in the context, matching Kivi's
// end_of_speech wire shape.
QJsonObject screenContextJson(const ScreenContext &context);

// Maps an AT-SPI role name to the AX role names Kivi sends.
QString atspiRoleToAx(const QString &role);

} // namespace Kivi
