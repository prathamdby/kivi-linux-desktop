#include "core/screen.h"

#include <QJsonArray>

namespace Kivi {

QJsonObject screenContextJson(const ScreenContext &context) {
    QJsonObject out;
    if (context.hasFocusedField) {
        const FocusedField &field = context.focusedField;
        QJsonObject object{{QStringLiteral("app_pid"), field.appPid}};
        if (!field.appBundleId.isEmpty())
            object.insert(QStringLiteral("app_bundle_id"), field.appBundleId);
        if (!field.appLocalizedName.isEmpty())
            object.insert(QStringLiteral("app_localized_name"), field.appLocalizedName);
        if (!field.role.isEmpty())
            object.insert(QStringLiteral("role"), field.role);
        if (!field.subrole.isEmpty())
            object.insert(QStringLiteral("subrole"), field.subrole);
        if (!field.title.isEmpty())
            object.insert(QStringLiteral("title"), field.title);
        if (!field.value.isEmpty())
            object.insert(QStringLiteral("value"), field.value);
        if (!field.description.isEmpty())
            object.insert(QStringLiteral("description"), field.description);
        if (!field.identifier.isEmpty())
            object.insert(QStringLiteral("identifier"), field.identifier);
        out.insert(QStringLiteral("focused_field"), object);
    }
    if (context.hasCursorContext
        && (!context.cursorContext.textBefore.isEmpty() || !context.cursorContext.textAfter.isEmpty())) {
        QJsonObject object;
        if (!context.cursorContext.textBefore.isEmpty())
            object.insert(QStringLiteral("text_before"), context.cursorContext.textBefore);
        if (!context.cursorContext.textAfter.isEmpty())
            object.insert(QStringLiteral("text_after"), context.cursorContext.textAfter);
        out.insert(QStringLiteral("cursor_context"), object);
    }
    if (!context.screenNodes.isEmpty()) {
        QJsonArray nodes;
        for (const ScreenNode &node : context.screenNodes) {
            QJsonObject object{
                {QStringLiteral("bundle_id"), node.bundleId},
                {QStringLiteral("role"), node.role},
                {QStringLiteral("depth"), node.depth},
                {QStringLiteral("used_visible_children"), node.usedVisibleChildren},
            };
            if (!node.appName.isEmpty())
                object.insert(QStringLiteral("app_name"), node.appName);
            if (!node.subrole.isEmpty())
                object.insert(QStringLiteral("subrole"), node.subrole);
            if (!node.title.isEmpty())
                object.insert(QStringLiteral("title"), node.title);
            if (!node.value.isEmpty())
                object.insert(QStringLiteral("value"), node.value);
            if (!node.description.isEmpty())
                object.insert(QStringLiteral("description"), node.description);
            if (!node.identifier.isEmpty())
                object.insert(QStringLiteral("identifier"), node.identifier);
            if (node.hasFrame) {
                object.insert(QStringLiteral("frame"), QJsonObject{
                    {QStringLiteral("x"), node.frame.x},
                    {QStringLiteral("y"), node.frame.y},
                    {QStringLiteral("width"), node.frame.width},
                    {QStringLiteral("height"), node.frame.height},
                });
            }
            if (node.hasIsFocused)
                object.insert(QStringLiteral("is_focused"), node.isFocused);
            if (node.hasIsSelected)
                object.insert(QStringLiteral("is_selected"), node.isSelected);
            nodes.append(object);
        }
        out.insert(QStringLiteral("screen_nodes"), nodes);
    }
    return out;
}

} // namespace Kivi
