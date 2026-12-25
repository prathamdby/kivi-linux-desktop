#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantList>

namespace Kivi {

QString everywhereScopeId(const QJsonObject &forest);

QJsonObject buildCreateMemoryRequest(const QString &creationId, const QString &word,
                                     const QString &description, const QString &category,
                                     const QString &scopeId, const QString &heardForm = QString());
QJsonObject buildEditMemoryRequest(const QString &word, const QString &description,
                                   const QString &category,
                                   const QJsonArray &preservedCategories = {});
// Keeps every category when the item already carries several or an unknown one;
// a single known category may still be changed by the edit form.
QJsonArray resolvedMemoryEditCategories(const QJsonObject &forest, const QString &id,
                                        const QString &requestedCategory);
QJsonObject buildCreateAliasRequest(const QString &creationId, const QString &heardForm);

// Flattens the memory forest for the dictionary and memory pages.
QVariantList dictionaryTermsFromForest(const QJsonObject &forest);
QVariantList memoryItemsFromForest(const QJsonObject &forest);
QVariantList memoryTombstonesFromForest(const QJsonObject &forest);

} // namespace Kivi
