#pragma once

#include "account/signup/errors.h"
#include "account/signup/kratos_requests.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>

namespace kivi::account {

inline QJsonObject objectOf(const HttpReply &reply) {
    return QJsonDocument::fromJson(reply.body).object();
}

inline QString actionOf(const QJsonObject &flow) {
    return flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
}

inline QString sessionTokenOf(const HttpReply &reply) {
    return reply.status == 200 ? objectOf(reply).value(QStringLiteral("session_token")).toString() : QString();
}

inline QString csrfTokenOf(const QJsonObject &flow) {
    for (const QJsonValue &node : flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject attributes = node.toObject().value(QStringLiteral("attributes")).toObject();
        if (attributes.value(QStringLiteral("name")).toString() == QLatin1String("csrf_token"))
            return attributes.value(QStringLiteral("value")).toString();
    }
    return {};
}

inline void addCsrf(QJsonObject &body, const QString &token) {
    if (!token.isEmpty())
        body.insert(QStringLiteral("csrf_token"), token);
}

inline bool passed(const QJsonObject &flow) {
    return flow.value(QStringLiteral("state")).toString() == QLatin1String("passed_challenge");
}

inline QDateTime expiryOf(const QJsonObject &flow) {
    const QString text = flow.value(QStringLiteral("expires_at")).toString();
    const QDateTime time = QDateTime::fromString(text, Qt::ISODateWithMs);
    return time.isValid() ? time : QDateTime::fromString(text, Qt::ISODate);
}

inline QString emailInMessages(const QJsonObject &flow) {
    static const QRegularExpression pattern(QStringLiteral("[A-Z0-9a-z._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}"));
    for (const QJsonValue &message : flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("messages")).toArray()) {
        const QRegularExpressionMatch match = pattern.match(message.toObject().value(QStringLiteral("text")).toString());
        if (match.hasMatch())
            return match.captured();
    }
    return {};
}

// A reply that is not JSON, or lacks what the flow needs, shows the step's own message.
inline AuthResult unusable(const HttpReply &reply, const QString &message) {
    return failureFromReply(reply, message, reply.status >= 500 ? FailureKind::ServiceUnavailable : FailureKind::Generic);
}

} // namespace kivi::account
