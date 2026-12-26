#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

namespace kivi::account {

// One sign-in as it is kept on this machine. The field names in storage are
// these names, and existing sign-ins depend on them.
struct Credentials {
    QString sessionToken;
    QString orgJwt;
    QDateTime orgJwtExpires;
    QString email;
    QString name;
    QString userId;
    QString orgId;
    QString workspaceId;

    // The organisation and workspace the current token was issued for, as the
    // body of a request for its successor.
    QJsonObject tenant() const;
    void setToken(const QString &jwt, const QDateTime &expires);

    QByteArray toJson() const;
    static Credentials fromJson(const QJsonObject &object);
};

// The expiry a token reply states, or a quarter of an hour from now.
QDateTime tokenExpiry(const QString &text);
// A time from the identity service; invalid when it states none.
QDateTime identityTime(const QString &text);

} // namespace kivi::account
