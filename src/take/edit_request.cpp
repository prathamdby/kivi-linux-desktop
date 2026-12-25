#include "take/edit_request.h"

using namespace Qt::StringLiterals;

namespace kivi::take {

QJsonObject editRequest(const QString &text, const QString &instruction, const QString &appClass,
                        const QString &appName) {
    QJsonObject body{
        {"text"_L1, text},
        {"mode"_L1, "text_edit"_L1},
        {"persona_slug"_L1, "global"_L1},
        {"edit_request_text"_L1, instruction},
    };
    if (!appClass.isEmpty())
        body.insert("app_bundle_id"_L1, appClass);
    if (!appName.isEmpty())
        body.insert("app_name"_L1, appName);
    return body;
}

QString editedText(const QJsonObject &reply) {
    return reply.value("text"_L1).toString();
}

} // namespace kivi::take
