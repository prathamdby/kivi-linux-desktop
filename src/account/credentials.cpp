#include "account/credentials.h"

#include <QJsonDocument>
#include <QRegularExpression>

namespace kivi::account {

namespace {

QJsonObject claims(const QString &jwt) {
    const QByteArray payload = QByteArray::fromBase64(
        jwt.section(QLatin1Char('.'), 1, 1).toLatin1(),
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QJsonDocument::fromJson(payload).object();
}

} // namespace

QJsonObject Credentials::tenant() const {
    QJsonObject tenant;
    const QJsonObject issued = claims(orgJwt);
    for (const QString &key : {QStringLiteral("org_id"), QStringLiteral("workspace_id")}) {
        const QString value = issued.value(key).toString();
        if (!value.isEmpty())
            tenant.insert(key, value);
    }
    return tenant;
}

void Credentials::setToken(const QString &jwt, const QDateTime &expires) {
    orgJwt = jwt;
    orgJwtExpires = expires;
    const QJsonObject issued = claims(jwt);
    orgId = issued.value(QStringLiteral("org_id")).toString();
    workspaceId = issued.value(QStringLiteral("workspace_id")).toString();
}

QByteArray Credentials::toJson() const {
    return QJsonDocument(QJsonObject{
                             {QStringLiteral("sessionToken"), sessionToken},
                             {QStringLiteral("orgJwt"), orgJwt},
                             {QStringLiteral("orgJwtExpires"), orgJwtExpires.toString(Qt::ISODateWithMs)},
                             {QStringLiteral("email"), email},
                             {QStringLiteral("name"), name},
                             {QStringLiteral("userId"), userId},
                             {QStringLiteral("orgId"), orgId},
                             {QStringLiteral("workspaceId"), workspaceId},
                         })
        .toJson(QJsonDocument::Compact);
}

Credentials Credentials::fromJson(const QJsonObject &object) {
    Credentials read;
    read.sessionToken = object.value(QStringLiteral("sessionToken")).toString();
    read.orgJwt = object.value(QStringLiteral("orgJwt")).toString();
    read.orgJwtExpires = tokenExpiry(object.value(QStringLiteral("orgJwtExpires")).toString());
    read.email = object.value(QStringLiteral("email")).toString();
    read.name = object.value(QStringLiteral("name")).toString();
    read.userId = object.value(QStringLiteral("userId")).toString();
    read.orgId = object.value(QStringLiteral("orgId")).toString();
    read.workspaceId = object.value(QStringLiteral("workspaceId")).toString();
    // The token's own claims win over the stored copies of them.
    const QJsonObject tenant = read.tenant();
    read.orgId = tenant.value(QStringLiteral("org_id")).toString(read.orgId);
    read.workspaceId = tenant.value(QStringLiteral("workspace_id")).toString(read.workspaceId);
    return read;
}

QDateTime identityTime(const QString &text) {
    static const QRegularExpression fraction(QStringLiteral("\\.(\\d{3})\\d+"));
    QString trimmed = text;
    trimmed.replace(fraction, QStringLiteral(".\\1"));
    QDateTime time = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!time.isValid())
        time = QDateTime::fromString(trimmed, Qt::ISODate);
    return time.isValid() ? time.toUTC() : QDateTime();
}

QDateTime tokenExpiry(const QString &text) {
    const QDateTime stated = identityTime(text);
    return stated.isValid() ? stated : QDateTime::currentDateTimeUtc().addSecs(900);
}

} // namespace kivi::account
