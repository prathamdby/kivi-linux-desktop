#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace Kivi {

struct MemoryGuardResult {
    bool allowed = true;
    QString error;
};

QStringList personalScopeIds(const QJsonObject &forest);
bool memoryTermIsReadOnly(const QJsonObject &forest, const QString &id);
MemoryGuardResult checkMemoryMutation(const QJsonObject &forest, const QString &id,
                                      const QString &operation);

} // namespace Kivi
