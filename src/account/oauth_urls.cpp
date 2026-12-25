#include "account/oauth_urls.h"

namespace kivi::account {

namespace {

QString encoded(const QString &value) {
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

} // namespace

QString loginFlowUrl(const Kivi::Endpoints &endpoints, const QString &returnTo) {
    return endpoints.kratos + QStringLiteral("self-service/login/api?return_to=") + encoded(returnTo)
           + QStringLiteral("&return_session_token_exchange_code=true");
}

QString googleStartUrl(const Kivi::Endpoints &endpoints, const QString &redirectUrl) {
    return endpoints.googleStart + QStringLiteral("?to=") + encoded(redirectUrl);
}

QString tokenExchangeUrl(const Kivi::Endpoints &endpoints, const QString &initCode, const QString &returnToCode) {
    return endpoints.kratos + QStringLiteral("sessions/token-exchange?init_code=") + encoded(initCode)
           + QStringLiteral("&return_to_code=") + encoded(returnToCode);
}

// Not QUrlQuery: a "+" in a code is a plus, not a space.
OAuthCallback parseOAuthCallback(const QUrl &url) {
    OAuthCallback callback;
    for (const QString &item : url.query(QUrl::FullyEncoded).split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
        const QString key = QUrl::fromPercentEncoding(item.section(QLatin1Char('='), 0, 0).toUtf8());
        const QString value = QUrl::fromPercentEncoding(item.section(QLatin1Char('='), 1).toUtf8());
        if (key == QLatin1String("code"))
            callback.code = value;
        else if (key == QLatin1String("error"))
            callback.error = value;
        else if (key == QLatin1String("flow"))
            callback.flow = value;
    }
    return callback;
}

} // namespace kivi::account
