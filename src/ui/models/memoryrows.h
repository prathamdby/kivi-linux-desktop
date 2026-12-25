#pragma once

#include <QJsonObject>
#include <QVariantList>

// The memory forest as the rows the Dictionary and Memory pages list.
namespace kivi::ui {

// Active words only; suppressions are not words a person added.
QVariantList dictionaryRows(const QJsonObject &forest);
QVariantList memoryRows(const QJsonObject &forest);
QVariantList tombstoneRows(const QJsonObject &forest);

} // namespace kivi::ui
