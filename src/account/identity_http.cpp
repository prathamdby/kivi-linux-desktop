#include "account/identity_http.h"
#include "core/client.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace kivi::account {

namespace {

// The service's own words where it has any.
Message failure(const QJsonObject &json, const QString &networkError, int status) {
    const QString shown = json.value(QStringLiteral("ui")).toObject().value(QStringLiteral("messages"))
                              .toArray().first().toObject().value(QStringLiteral("text")).toString();
    for (const QString &text : {shown, json.value(QStringLiteral("message")).toString(),
                                json.value(QStringLiteral("error_description")).toString()}) {
        if (!text.isEmpty())
            return {nullptr, {}, text};
    }
    if (status == 401 || status == 403)
        return {QT_TRANSLATE_NOOP("Kivi", "That email and password don't match."), {}, {}};
    if (status == 429)
        return {QT_TRANSLATE_NOOP("Kivi", "Too many attempts. Wait a moment and try again."), {}, {}};
    if (status > 0)
        return {QT_TRANSLATE_NOOP("Kivi", "Sarvam returned HTTP %1."), {QString::number(status)}, {}};
    if (networkError.contains(QStringLiteral("aborted"), Qt::CaseInsensitive))
        return {QT_TRANSLATE_NOOP("Kivi", "Sarvam took too long to answer."), {}, {}};
    if (networkError.isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "Could not reach Sarvam."), {}, {}};
    return {nullptr, {}, networkError};
}

} // namespace

void IdentityHttp::send(const QByteArray &method, const QString &url, const QByteArray &body,
                        const Headers &headers, int timeoutMs, QObject *context, Callback callback) {
    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("User-Agent", QByteArray("Kivi/") + Kivi::kClientVersion
                                           + QByteArrayLiteral(" (Windows NT 10.0; X64)"));
    for (const auto &header : headers)
        request.setRawHeader(header.first, header.second);
    QNetworkReply *reply = m_network.sendCustomRequest(request, method, body);
    reply->setParent(context);
    QTimer::singleShot(timeoutMs, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, context, [reply, callback = std::move(callback)] {
        reply->deleteLater();
        IdentityResponse response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        response.raw = reply->readAll();
        response.json = QJsonDocument::fromJson(response.raw).object();
        response.ok = reply->error() == QNetworkReply::NoError && response.status >= 200 && response.status < 300;
        if (!response.ok)
            response.error = failure(response.json, reply->errorString(), response.status);
        callback(response);
    });
}

} // namespace kivi::account
