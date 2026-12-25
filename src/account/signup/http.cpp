#include "account/signup/http.h"

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkRequest>
#include <QTimer>

#include <memory>

namespace kivi::account {

class HttpTransport::CookieJar : public QNetworkCookieJar {
public:
    CookieJar(bool keep, QObject *parent = nullptr) : QNetworkCookieJar(parent), m_keep(keep) {}
    void clear() { setAllCookies({}); }
    QList<QNetworkCookie> cookiesForUrl(const QUrl &url) const override {
        return m_keep ? QNetworkCookieJar::cookiesForUrl(url) : QList<QNetworkCookie>();
    }
    bool setCookiesFromUrl(const QList<QNetworkCookie> &cookies, const QUrl &url) override {
        return m_keep && QNetworkCookieJar::setCookiesFromUrl(cookies, url);
    }
    bool insertCookie(const QNetworkCookie &cookie) override { return m_keep && QNetworkCookieJar::insertCookie(cookie); }

private:
    bool m_keep;
};

HttpTransport::HttpTransport(int timeoutMs, bool keepCookies, QObject *parent)
    : QObject(parent), m_timeoutMs(timeoutMs), m_keepCookies(keepCookies) {
    m_jar = new CookieJar(keepCookies, this);
    m_network.setCookieJar(m_jar);
}

void HttpTransport::setUserAgent(const QByteArray &userAgent) {
    m_userAgent = userAgent;
}

void HttpTransport::clearCookies() {
    m_jar->clear();
}

void HttpTransport::abortAll() {
    const QList<QNetworkReply *> replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void HttpTransport::finishOutstanding() {
    const QList<QNetworkReply *> replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply->isRunning())
            reply->abort();
    }
}

QUrl endpointUrl(const QUrl &base, const QString &path) {
    QString text = base.toString();
    if (!text.endsWith(QLatin1Char('/')))
        text += QLatin1Char('/');
    return QUrl(text + path);
}

void HttpTransport::get(const QUrl &url, Callback callback) {
    send(QByteArrayLiteral("GET"), url, {}, std::move(callback));
}

void HttpTransport::postJson(const QUrl &url, const QJsonObject &body, Callback callback) {
    send(QByteArrayLiteral("POST"), url, QJsonDocument(body).toJson(QJsonDocument::Compact), std::move(callback));
}

void HttpTransport::send(const QByteArray &method, const QUrl &url, const QByteArray &body, Callback callback) {
    QNetworkRequest request{url};
    request.setRawHeader("Accept", QByteArrayLiteral("application/json"));
    if (!body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!m_userAgent.isEmpty())
        request.setRawHeader("User-Agent", m_userAgent);
    if (!m_keepCookies) {
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    }
    QNetworkReply *reply = m_network.sendCustomRequest(request, method, body);
    auto timedOut = std::make_shared<bool>(false);
    QTimer::singleShot(m_timeoutMs, reply, [reply, timedOut] {
        if (reply->isRunning()) {
            *timedOut = true;
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [reply, timedOut, callback = std::move(callback)] {
        HttpReply result;
        result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.body = reply->readAll();
        const QList<QNetworkReply::RawHeaderPair> headers = reply->rawHeaderPairs();
        for (const QNetworkReply::RawHeaderPair &header : headers)
            result.headers.insert(header.first.toLower(), header.second);
        const QUrl finalUrl = reply->url();
        result.host = finalUrl.host();
        result.path = finalUrl.path();
        result.timedOut = *timedOut;
        if (result.status == 0) {
            result.networkError = reply->errorString();
            result.networkCode = reply->error();
        }
        reply->deleteLater();
        if (callback)
            callback(result);
    });
}

} // namespace kivi::account
