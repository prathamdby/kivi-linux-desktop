#include "account/signup/errors.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocale>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace kivi::account {

namespace {

QString folded(const QString &text) {
    return QLocale::c().toLower(text);
}

bool isDuplicateResource(const QString &text) {
    const QString lower = folded(text);
    if (lower.contains(QStringLiteral("exists already")) || lower.contains(QStringLiteral("already exists")))
        return true;
    return lower.contains(QStringLiteral("insert or update")) && lower.contains(QStringLiteral("resource"));
}

bool isPasswordPolicyRejection(const QString &text) {
    return folded(text).contains(QStringLiteral("data breach"));
}

bool isIdentifierSimilarityRejection(const QString &text) {
    return text.contains(QStringLiteral("too similar to the identifier"), Qt::CaseInsensitive);
}

QString validRayId(const QByteArray &raw) {
    static const QRegularExpression pattern(QStringLiteral("\\A[0-9a-fA-F]{16,32}(?:-[A-Za-z0-9]{2,12})?\\z"));
    const QString value = QString::fromLatin1(raw).trimmed();
    return pattern.match(value).hasMatch() ? value : QString();
}

} // namespace

QString snakeCase(const QString &pascal) {
    QString out;
    out.reserve(pascal.size() + 4);
    for (int i = 0; i < pascal.size(); ++i) {
        const QChar character = pascal.at(i);
        if (character.isUpper() && i > 0) {
            const QChar previous = pascal.at(i - 1);
            if (previous.isLower() || previous.isDigit())
                out += QLatin1Char('_');
        }
        out += character.toLower();
    }
    return out;
}

QString failureKindName(FailureKind kind) {
    switch (kind) {
    case FailureKind::Generic: return QStringLiteral("Generic");
    case FailureKind::InvalidCredentials: return QStringLiteral("InvalidCredentials");
    case FailureKind::SettingsConflict: return QStringLiteral("SettingsConflict");
    case FailureKind::PasswordRejected: return QStringLiteral("PasswordRejected");
    case FailureKind::EmailVerificationRequired: return QStringLiteral("EmailVerificationRequired");
    case FailureKind::ServiceUnavailable: return QStringLiteral("ServiceUnavailable");
    case FailureKind::PasswordTooSimilar: return QStringLiteral("PasswordTooSimilar");
    case FailureKind::EmailAliasRejected: return QStringLiteral("EmailAliasRejected");
    case FailureKind::CompanyEmailRequiresSso: return QStringLiteral("CompanyEmailRequiresSso");
    case FailureKind::CodeExpired: return QStringLiteral("CodeExpired");
    case FailureKind::Network: return QStringLiteral("Network");
    }
    return QStringLiteral("Generic");
}

QString presentationName(Presentation presentation) {
    switch (presentation) {
    case Presentation::Default: return QStringLiteral("Default");
    case Presentation::Connection: return QStringLiteral("Connection");
    case Presentation::ServiceUnavailable: return QStringLiteral("ServiceUnavailable");
    case Presentation::RateLimited: return QStringLiteral("RateLimited");
    case Presentation::RegionUnavailable: return QStringLiteral("RegionUnavailable");
    case Presentation::SecurityCheck: return QStringLiteral("SecurityCheck");
    case Presentation::Storage: return QStringLiteral("Storage");
    }
    return QStringLiteral("Default");
}

ClassifiedResponse classifyResponse(const HttpReply &reply) {
    ClassifiedResponse classified;
    if (!reply.hasResponse()) {
        classified.presentation = Presentation::Connection;
        return classified;
    }
    const QByteArray contentType = reply.headers.value("content-type").trimmed().toLower();
    const QByteArray mediaType = contentType.split(';').value(0).trimmed();
    const QByteArray cfMitigated = reply.headers.value("cf-mitigated").trimmed();
    classified.rayId = validRayId(reply.headers.value("cf-ray"));

    bool geoBlocked = false;
    if (reply.status == 403) {
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        if (document.isObject()) {
            const QJsonValue error = document.object().value(QStringLiteral("error"));
            if (error.isObject() && error.toObject().value(QStringLiteral("code")).toString() == QLatin1String("GEO_BLOCKED"))
                geoBlocked = true;
        }
    }
    if (geoBlocked) {
        classified.presentation = Presentation::RegionUnavailable;
    } else if (cfMitigated.compare("challenge", Qt::CaseInsensitive) == 0
               || (reply.status == 403 && mediaType == QByteArrayLiteral("text/html"))) {
        classified.presentation = Presentation::SecurityCheck;
    } else if (reply.status >= 500 && reply.status <= 599) {
        classified.presentation = Presentation::ServiceUnavailable;
    } else if (reply.status == 429) {
        classified.presentation = Presentation::RateLimited;
    } else {
        classified.presentation = Presentation::Default;
    }
    return classified;
}

ResponseTrace traceOf(const HttpReply &reply, const QDateTime &nowUtc) {
    if (!reply.hasResponse())
        return {};
    ResponseTrace trace;
    trace.host = reply.host;
    trace.path = reply.path;
    trace.status = reply.status;
    trace.rayId = classifyResponse(reply).rayId;
    trace.atUtc = nowUtc.toUTC();
    return trace;
}

ParsedError parseKratosError(const HttpReply &reply, const QString &fallback) {
    ParsedError parsed;
    if (!reply.hasResponse()) {
        parsed.kind = FailureKind::Network;
        parsed.message = reply.networkError;
        return parsed;
    }
    if (reply.status >= 500) {
        parsed.kind = FailureKind::ServiceUnavailable;
        parsed.message = QStringLiteral("%1 (HTTP %2)").arg(fallback).arg(reply.status);
        return parsed;
    }
    const QJsonDocument document = QJsonDocument::fromJson(reply.body);
    if (!document.isObject()) {
        parsed.kind = FailureKind::Generic;
        parsed.message = QStringLiteral("%1 (HTTP %2)").arg(fallback).arg(reply.status);
        return parsed;
    }
    const QJsonObject root = document.object();
    const QJsonValue errorValue = root.value(QStringLiteral("error"));
    if (errorValue.isObject()) {
        const QJsonObject error = errorValue.toObject();
        const QJsonValue reasonValue = error.value(QStringLiteral("reason"));
        const QJsonValue messageValue = error.value(QStringLiteral("message"));
        QString reason;
        if (reasonValue.isString())
            reason = reasonValue.toString();
        else if (messageValue.isString())
            reason = messageValue.toString();
        else
            reason = QStringLiteral("Unknown error");
        if (reason.contains(QStringLiteral("verified"), Qt::CaseInsensitive)) {
            parsed.kind = FailureKind::EmailVerificationRequired;
            parsed.message = reason;
            if (error.value(QStringLiteral("id")).toString() == QLatin1String("session_verified_address_required")) {
                const QJsonValue continueWith = error.value(QStringLiteral("details"))
                                                    .toObject()
                                                    .value(QStringLiteral("continue_with"));
                if (continueWith.isArray()) {
                    for (const QJsonValue &entry : continueWith.toArray()) {
                        const QJsonObject item = entry.toObject();
                        if (item.value(QStringLiteral("action")).toString() != QLatin1String("show_verification_ui"))
                            continue;
                        const QJsonObject flow = item.value(QStringLiteral("flow")).toObject();
                        const QJsonValue address = flow.value(QStringLiteral("verifiable_address"));
                        parsed.email = address.isString() ? address.toString() : QString();
                        const QJsonValue flowId = flow.value(QStringLiteral("id"));
                        parsed.flowId = flowId.isString() ? flowId.toString() : QString();
                        return parsed;
                    }
                }
            }
            return parsed;
        }
        if (isDuplicateResource(reason)) {
            parsed.kind = FailureKind::SettingsConflict;
            parsed.message = reason;
            return parsed;
        }
        parsed.kind = FailureKind::Generic;
        parsed.message = reason;
        return parsed;
    }
    const QJsonValue uiValue = root.value(QStringLiteral("ui"));
    if (uiValue.isObject()) {
        const QJsonObject ui = uiValue.toObject();
        QStringList messages;
        QList<qint64> ids;
        auto collect = [&](const QJsonArray &list) {
            for (const QJsonValue &entry : list) {
                const QJsonObject item = entry.toObject();
                if (item.value(QStringLiteral("type")).toString() != QLatin1String("error"))
                    continue;
                const QJsonValue textValue = item.value(QStringLiteral("text"));
                if (!textValue.isString())
                    continue;
                messages.append(textValue.toString());
                const QJsonValue idValue = item.value(QStringLiteral("id"));
                if (idValue.isDouble()) {
                    const double number = idValue.toDouble();
                    if (number == static_cast<double>(static_cast<qint64>(number)))
                        ids.append(static_cast<qint64>(number));
                }
            }
        };
        if (ui.value(QStringLiteral("messages")).isArray())
            collect(ui.value(QStringLiteral("messages")).toArray());
        if (ui.value(QStringLiteral("nodes")).isArray()) {
            for (const QJsonValue &node : ui.value(QStringLiteral("nodes")).toArray()) {
                const QJsonObject object = node.toObject();
                if (object.value(QStringLiteral("messages")).isArray())
                    collect(object.value(QStringLiteral("messages")).toArray());
            }
        }
        const QString joined = messages.join(QStringLiteral(". "));
        for (const QString &text : messages) {
            if (isDuplicateResource(text)) {
                parsed.kind = FailureKind::SettingsConflict;
                parsed.message = joined;
                return parsed;
            }
        }
        if (ids.contains(4000034)
            || std::any_of(messages.cbegin(), messages.cend(), isPasswordPolicyRejection)) {
            parsed.kind = FailureKind::PasswordRejected;
            parsed.message = joined;
            return parsed;
        }
        if (ids.contains(4000031)
            || std::any_of(messages.cbegin(), messages.cend(), isIdentifierSimilarityRejection)) {
            parsed.kind = FailureKind::PasswordTooSimilar;
            parsed.message = joined;
            return parsed;
        }
        if (ids.contains(1003)) {
            parsed.kind = FailureKind::EmailAliasRejected;
            parsed.message = joined;
            return parsed;
        }
        if (ids.contains(1002)) {
            parsed.kind = FailureKind::CompanyEmailRequiresSso;
            parsed.message = joined;
            return parsed;
        }
        if (!messages.isEmpty()) {
            parsed.kind = FailureKind::InvalidCredentials;
            parsed.message = joined;
            return parsed;
        }
        parsed.kind = FailureKind::InvalidCredentials;
        parsed.message = QStringLiteral("The provided credentials are invalid. Please check your email and password.");
        return parsed;
    }
    parsed.kind = FailureKind::Generic;
    parsed.message = QStringLiteral("%1 (HTTP %2)").arg(fallback).arg(reply.status);
    return parsed;
}

AuthResult failureFromReply(const HttpReply &reply, const QString &message, FailureKind kind, Outcome outcome) {
    AuthResult result = AuthResult::failure(message, outcome);
    result.kind = kind;
    const ClassifiedResponse classified = classifyResponse(reply);
    result.presentation = classified.presentation;
    result.statusCode = reply.status;
    result.rayId = classified.rayId;
    if (reply.hasResponse()) {
        result.errorDetail = QStringLiteral("kratos: %1 (HTTP %2)").arg(snakeCase(failureKindName(kind))).arg(reply.status);
    } else if (reply.timedOut) {
        result.errorDetail = QStringLiteral("timed_out");
    } else if (reply.networkCode == QNetworkReply::SslHandshakeFailedError) {
        result.errorDetail = QStringLiteral("tls");
    } else if (reply.networkCode == QNetworkReply::ConnectionRefusedError) {
        result.errorDetail = QStringLiteral("socket: ConnectionRefused");
    } else if (reply.networkCode == QNetworkReply::HostNotFoundError) {
        result.errorDetail = QStringLiteral("socket: HostNotFound");
    } else {
        result.errorDetail = QStringLiteral("http_request: network_error");
    }
    return result;
}

} // namespace kivi::account
