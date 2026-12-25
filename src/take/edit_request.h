#pragma once

#include <QJsonObject>
#include <QString>

namespace kivi::take {

// The /v1/edit body for a spoken instruction on text selected in another app.
QJsonObject editRequest(const QString &text, const QString &instruction, const QString &appClass,
                        const QString &appName);
QString editedText(const QJsonObject &reply);

} // namespace kivi::take
