#include "account/token_mint.h"

#include "account/credentials.h"

#include <QJsonDocument>
#include <QTimer>

namespace kivi::account {

namespace {

struct Mint {
    IdentityHttp &http;
    Kivi::Endpoints endpoints;
    Kivi::Timings timings;
    QString sessionToken;
    QObject *context;
    std::function<void(const MintedToken &)> done;
};

// A membership granted moments ago can take a few tries to show.
void attempt(const Mint &mint, const QJsonObject &tenant, int tries) {
    mint.http.send(
        "POST", mint.endpoints.auth + QStringLiteral("api/v2/auth/jwt"),
        QJsonDocument(tenant).toJson(QJsonDocument::Compact),
        {{"X-Session-Token", mint.sessionToken.toUtf8()}}, mint.timings.account.request, mint.context,
        [mint, tenant, tries](const IdentityResponse &response) {
            if (!response.ok) {
                const QString code = response.status == 403
                                         ? response.json.value(QStringLiteral("error")).toString()
                                         : QString();
                const bool notMember = code == QLatin1String("NOT_AN_ORG_MEMBER");
                if (notMember && tries < 2) {
                    const int wait = tries == 0 ? mint.timings.account.mintRetryFirst
                                                : mint.timings.account.mintRetrySecond;
                    QTimer::singleShot(wait, mint.context,
                                       [mint, tenant, tries] { attempt(mint, tenant, tries + 1); });
                    return;
                }
                if (!tenant.isEmpty() && (notMember || code == QLatin1String("WORKSPACE_ACCESS_DENIED"))) {
                    attempt(mint, {}, 0);
                    return;
                }
                mint.done({false, {}, {},
                           {QT_TRANSLATE_NOOP("Kivi", "Could not start your Kivi session: %1"),
                            {response.error.english()}, {}}});
                return;
            }
            const QString token = response.json.value(QStringLiteral("token")).toString();
            if (token.isEmpty()) {
                mint.done({false, {}, {},
                           {QT_TRANSLATE_NOOP("Kivi", "Sarvam did not return a Kivi session token."), {}, {}}});
                return;
            }
            mint.done({true, token, tokenExpiry(response.json.value(QStringLiteral("expires_at")).toString()), {}});
        });
}

} // namespace

void mintToken(IdentityHttp &http, const Kivi::Endpoints &endpoints, const Kivi::Timings &timings,
               const QString &sessionToken, const QJsonObject &tenant, QObject *context,
               std::function<void(const MintedToken &)> done) {
    attempt({http, endpoints, timings, sessionToken, context, std::move(done)}, tenant, 0);
}

} // namespace kivi::account
