#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

// The Settings rail: three groups and nine panes in Windows order.
namespace Kivi {

// Each group is {id, title, panes: [{id, title}]}; the last group has no title.
QVariantList settingsPaneGroups();
QStringList settingsPaneIds();
// Maps ids that older builds stored to today's pane ids.
QString normalizeSettingsPaneId(const QString &id);
QString settingsPaneTitle(const QString &id);

} // namespace Kivi
