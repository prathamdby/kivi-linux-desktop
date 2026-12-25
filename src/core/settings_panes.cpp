#include "core/settings_panes.h"

#include <QVariantMap>

namespace Kivi {

namespace {

QVariantMap pane(const char *id, const char *title)
{
    return {{QStringLiteral("id"), QString::fromUtf8(id)}, {QStringLiteral("title"), QString::fromUtf8(title)}};
}

QVariantMap group(const char *id, const char *title, const QVariantList &panes)
{
    QVariantMap map = pane(id, title);
    map.insert(QStringLiteral("panes"), panes);
    return map;
}

} // namespace

QVariantList settingsPaneGroups()
{
    return {
        group("kivi", "Kivi",
              {pane("general", "General"), pane("shortcuts", "Shortcuts"), pane("orb", "The orb"),
               pane("microphone", "Microphone"), pane("permissions", "Permissions")}),
        group("you", "You",
              {pane("privacy", "Privacy & data"), pane("plan", "Plan & billing"), pane("account", "Account")}),
        group("app", "", {pane("about", "About")}),
    };
}

QStringList settingsPaneIds()
{
    QStringList ids;
    const QVariantList groups = settingsPaneGroups();
    for (const QVariant &entry : groups) {
        const QVariantList panes = entry.toMap().value(QStringLiteral("panes")).toList();
        for (const QVariant &item : panes)
            ids.append(item.toMap().value(QStringLiteral("id")).toString());
    }
    return ids;
}

QString normalizeSettingsPaneId(const QString &id)
{
    if (id == QLatin1String("dataPrivacy"))
        return QStringLiteral("privacy");
    if (id == QLatin1String("system"))
        return QStringLiteral("microphone");
    if (id == QLatin1String("advanced"))
        return QStringLiteral("about");
    if (id == QLatin1String("org"))
        return QStringLiteral("plan");
    return id;
}

QString settingsPaneTitle(const QString &id)
{
    const QString wanted = normalizeSettingsPaneId(id);
    const QVariantList groups = settingsPaneGroups();
    for (const QVariant &entry : groups) {
        const QVariantList panes = entry.toMap().value(QStringLiteral("panes")).toList();
        for (const QVariant &item : panes) {
            const QVariantMap map = item.toMap();
            if (map.value(QStringLiteral("id")).toString() == wanted)
                return map.value(QStringLiteral("title")).toString();
        }
    }
    return {};
}

} // namespace Kivi
