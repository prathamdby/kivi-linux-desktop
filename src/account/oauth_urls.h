#pragma once

#include "core/endpoints.h"

#include <QString>
#include <QUrl>

// The addresses of the official browser sign-in: a login flow, Google through
// Kivi's landing page, back to the loopback address, then a token exchange.
namespace kivi::account {

QString loginFlowUrl(const Kivi::Endpoints &endpoints, const QString &returnTo);
QString googleStartUrl(const Kivi::Endpoints &endpoints, const QString &redirectUrl);
QString tokenExchangeUrl(const Kivi::Endpoints &endpoints, const QString &initCode, const QString &returnToCode);

struct OAuthCallback {
    QString code;
    QString error;
    QString flow;
};

OAuthCallback parseOAuthCallback(const QUrl &url);

} // namespace kivi::account
