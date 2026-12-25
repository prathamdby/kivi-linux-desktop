#pragma once

#include "core/ports.h"

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QUrl>
#include <optional>

namespace kivi::account {

// JSON requests to Kivi's service with the account's token. A rejected token is
// refreshed and the request sent once more.
class KiviApi : public QObject {
public:
    using Tokens = std::function<void(QObject *context, BearerCallback callback)>;
    using Callback = std::function<void(bool ok, int status, const QJsonDocument &document, const Message &error)>;

    KiviApi(Tokens bearer, Tokens refresh, const QString &baseUrl, int timeoutMs, QObject *parent = nullptr);

    // `path` is relative to the service, or a whole URL. Dropped, and the
    // request aborted, if `context` is destroyed first.
    void send(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
              QObject *context, Callback callback);

private:
    struct Call {
        QByteArray method;
        QUrl url;
        QByteArray body;
        QObject *context;
        Callback callback;
        // What came with a 401, for when no new token follows it.
        QJsonDocument rejected;
    };

    void start(const Call &call, const Tokens &tokens, bool mayRefresh);
    void transmit(const Call &call, const QString &bearer, bool mayRefresh);

    QNetworkAccessManager m_network;
    Tokens m_bearer;
    Tokens m_refresh;
    QUrl m_baseUrl;
    int m_timeoutMs;
};

} // namespace kivi::account
