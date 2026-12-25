#pragma once

#include "account/identity_http.h"
#include "core/endpoints.h"
#include "core/timings.h"

#include <QDateTime>

namespace kivi::account {

struct MintedToken {
    bool ok = false;
    QString token;
    QDateTime expires;
    Message error;
};

// Exchanges a session token for the token Kivi's service accepts, for the
// given organisation and workspace or, with none, the account's defaults. A
// tenant the person has lost falls back to the defaults.
void mintToken(IdentityHttp &http, const Kivi::Endpoints &endpoints, const Kivi::Timings &timings,
               const QString &sessionToken, const QJsonObject &tenant, QObject *context,
               std::function<void(const MintedToken &)> done);

} // namespace kivi::account
