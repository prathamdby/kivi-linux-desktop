#include "account/kivi_api.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

namespace kivi::account {

namespace {

Message failure(const QJsonObject &json, int status, const QString &networkError) {
    for (const QString &key : {QStringLiteral("error"), QStringLiteral("message"), QStringLiteral("detail")}) {
        const QJsonValue value = json.value(key);
        const QString text = (value.isObject() ? value.toObject().value(QStringLiteral("message")) : value)
                                 .toString().trimmed();
        if (!text.isEmpty())
            return {nullptr, {}, text};
    }
    if (status > 0)
        return {QT_TRANSLATE_NOOP("Kivi", "Request failed (HTTP %1)."), {QString::number(status)}, {}};
    if (!networkError.isEmpty())
        return {nullptr, {}, networkError};
    return {QT_TRANSLATE_NOOP("Kivi", "Request failed."), {}, {}};
}

} // namespace

KiviApi::KiviApi(Tokens bearer, Tokens refresh, const QString &baseUrl, int timeoutMs, QObject *parent)
    : QObject(parent), m_bearer(std::move(bearer)), m_refresh(std::move(refresh)),
      m_baseUrl(baseUrl.endsWith(QLatin1Char('/')) ? baseUrl : baseUrl + QLatin1Char('/')), m_timeoutMs(timeoutMs) {}

void KiviApi::send(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
                   QObject *context, Callback callback) {
    // A leading slash would drop part of the service's address, and two name another host.
    QString relative = path;
    while (relative.startsWith(QLatin1Char('/')))
        relative.remove(0, 1);
    const QUrl url(relative);
    start({method, url.scheme().isEmpty() ? m_baseUrl.resolved(url) : url,
           body ? QJsonDocument(*body).toJson(QJsonDocument::Compact) : QByteArray(), context, std::move(callback), {}},
          m_bearer, true);
}

void KiviApi::start(const Call &call, const Tokens &tokens, bool mayRefresh) {
    tokens(call.context, [self = QPointer<KiviApi>(this), call, mayRefresh](bool ok, const QString &bearer,
                                                                          const QString &error) {
        if (!self)
            return;
        if (ok && !bearer.isEmpty()) {
            self->transmit(call, bearer, mayRefresh);
            return;
        }
        // Without a status the request never left; with 401 the refresh failed.
        const Message fallback = mayRefresh ? Message{QT_TRANSLATE_NOOP("Kivi", "Not signed in."), {}, {}}
                                            : Message{QT_TRANSLATE_NOOP("Kivi", "Session expired."), {}, {}};
        call.callback(false, mayRefresh ? 0 : 401, call.rejected,
                      error.isEmpty() ? fallback : Message::text(error));
    });
}

void KiviApi::transmit(const Call &call, const QString &bearer, bool mayRefresh) {
    QNetworkRequest request(call.url);
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    if (!call.body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(m_timeoutMs);
    QNetworkReply *reply = call.method == "GET" && call.body.isEmpty()
                               ? m_network.get(request)
                               : m_network.sendCustomRequest(request, call.method, call.body);
    reply->setParent(call.context);
    // The reply goes with its context, and this connection with the reply or with us.
    connect(reply, &QNetworkReply::finished, this, [this, reply, call, mayRefresh] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll());
        if (status == 401 && mayRefresh) {
            Call again = call;
            again.rejected = document;
            start(again, m_refresh, false);
            return;
        }
        const bool ok = status >= 200 && status < 300;
        call.callback(ok, status, document,
                      ok ? Message() : failure(document.object(), status, reply->errorString()));
    });
}

} // namespace kivi::account
