#include "account/api.h"
#include "core/timings.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace {

QString errorMessage(const QJsonObject &json, int status, const QString &fallback) {
    for (const QString &key : {QStringLiteral("error"), QStringLiteral("message"), QStringLiteral("detail")}) {
        const QJsonValue value = json.value(key);
        if (value.isString()) {
            const QString text = value.toString().trimmed();
            if (!text.isEmpty())
                return text;
        } else if (value.isObject()) {
            const QString text = value.toObject().value(QStringLiteral("message")).toString().trimmed();
            if (!text.isEmpty())
                return text;
        }
    }
    if (!fallback.isEmpty())
        return fallback;
    return status > 0 ? QStringLiteral("Request failed (HTTP %1).").arg(status)
                      : QStringLiteral("Request failed.");
}

} // namespace

KiviApi::KiviApi(BearerFetcher bearer, BearerFetcher refresh, QObject *parent)
    : QObject(parent), m_bearer(std::move(bearer)), m_refresh(std::move(refresh)) {}

void KiviApi::setBaseUrl(const QUrl &baseUrl) {
    QUrl normalized = baseUrl;
    if (!normalized.path().endsWith(QLatin1Char('/')))
        normalized.setPath(normalized.path() + QLatin1Char('/'));
    m_baseUrl = normalized;
}

QUrl KiviApi::urlFor(const QString &path) const {
    const QUrl absolute(path);
    if (!absolute.scheme().isEmpty())
        return absolute;
    QString relative = path;
    while (relative.startsWith(QLatin1Char('/')))
        relative.remove(0, 1);
    return m_baseUrl.resolved(QUrl(relative));
}

void KiviApi::get(const QString &path, Callback callback) {
    send("GET", path, QByteArray(), false, std::move(callback));
}

void KiviApi::getDocument(const QString &path, DocumentCallback callback) {
    sendDocument("GET", path, QByteArray(), false, std::move(callback));
}

void KiviApi::post(const QString &path, const QJsonObject &body, Callback callback) {
    send("POST", path, QJsonDocument(body).toJson(QJsonDocument::Compact), false, std::move(callback));
}

void KiviApi::patch(const QString &path, const QJsonObject &body, Callback callback) {
    send("PATCH", path, QJsonDocument(body).toJson(QJsonDocument::Compact), false, std::move(callback));
}

void KiviApi::put(const QString &path, const QJsonObject &body, Callback callback) {
    send("PUT", path, QJsonDocument(body).toJson(QJsonDocument::Compact), false, std::move(callback));
}

void KiviApi::del(const QString &path, Callback callback) {
    send("DELETE", path, QByteArray(), false, std::move(callback));
}

void KiviApi::send(const QByteArray &method, const QString &path, const QByteArray &body, bool retried,
                   Callback callback) {
    sendDocument(method, path, body, retried,
                 [callback = std::move(callback)](bool ok, int status, const QJsonDocument &document,
                                                 const QString &error) {
                     callback(ok, status, document.isObject() ? document.object() : QJsonObject(), error);
                 });
}

void KiviApi::sendDocument(const QByteArray &method, const QString &path, const QByteArray &body, bool retried,
                           DocumentCallback callback) {
    if (!m_bearer) {
        callback(false, 0, QJsonDocument(), QStringLiteral("Not signed in."));
        return;
    }
    m_bearer([this, method, path, body, retried, callback = std::move(callback)](
                 bool ok, const QString &bearer, const QString &error) {
        if (!ok || bearer.isEmpty()) {
            callback(false, 0, QJsonDocument(), error.isEmpty() ? QStringLiteral("Not signed in.") : error);
            return;
        }
        sendWithBearerDocument(method, path, body, bearer, retried, callback);
    });
}

void KiviApi::sendWithBearerDocument(const QByteArray &method, const QString &path, const QByteArray &body,
                                     const QString &bearer, bool retried, DocumentCallback callback) {
    QNetworkRequest request(urlFor(path));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    if (!body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(Kivi::kTimings.account.request);

    QNetworkReply *reply = nullptr;
    if (method == "GET" && body.isEmpty())
        reply = m_network.get(request);
    else
        reply = m_network.sendCustomRequest(request, method, body);

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, method, path, body, retried, callback = std::move(callback)]() mutable {
                reply->deleteLater();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray raw = reply->readAll();
                const QJsonDocument document = QJsonDocument::fromJson(raw);
                const QJsonObject json = document.isObject() ? document.object() : QJsonObject();

                if (status == 401 && !retried && m_refresh) {
                    m_refresh([this, method, path, body, callback = std::move(callback), document, json](
                                  bool ok, const QString &newBearer, const QString &error) {
                        if (!ok || newBearer.isEmpty()) {
                            callback(false, 401, document,
                                     error.isEmpty() ? QStringLiteral("Session expired.") : error);
                            return;
                        }
                        sendWithBearerDocument(method, path, body, newBearer, true, callback);
                    });
                    return;
                }

                if (status >= 200 && status < 300) {
                    callback(true, status, document, QString());
                    return;
                }
                const QString fallback = status > 0 ? QString() : reply->errorString();
                callback(false, status, document, errorMessage(json, status, fallback));
            });
}
