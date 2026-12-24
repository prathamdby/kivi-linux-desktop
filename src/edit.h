#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace Kivi {

// Builds the same /v1/edit body as Kivi's LiveEditService for a spoken
// text_edit instruction on an external selection.
inline QJsonObject buildTextEditRequest(const QString &text, const QString &instruction,
                                        const QString &appBundleId, const QString &appName) {
    QJsonObject body{
        {QStringLiteral("text"), text},
        {QStringLiteral("mode"), QStringLiteral("text_edit")},
        {QStringLiteral("persona_slug"), QStringLiteral("global")},
        {QStringLiteral("edit_request_text"), instruction},
    };
    if (!appBundleId.isEmpty())
        body.insert(QStringLiteral("app_bundle_id"), appBundleId);
    if (!appName.isEmpty())
        body.insert(QStringLiteral("app_name"), appName);
    return body;
}

// Reads the edited text from /v1/edit's EditEndpointResult JSON.
inline QString editResultText(const QJsonObject &json) {
    const QJsonValue text = json.value(QStringLiteral("text"));
    return text.isString() ? text.toString() : QString();
}

} // namespace Kivi
