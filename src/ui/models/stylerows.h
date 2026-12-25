#pragma once

#include <QJsonObject>
#include <QVariantList>

// The styles snapshot (/v2/persona-styles) as the rows the Styles page lists.
namespace kivi::ui {

QVariantList personaRows(const QJsonObject &snapshot);
// Most used first; apps the server only suggests are left out.
QVariantList styledAppRows(const QJsonObject &snapshot);
QVariantList everywhereRuleRows(const QJsonObject &snapshot);

} // namespace kivi::ui
