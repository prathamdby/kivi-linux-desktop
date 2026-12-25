#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

namespace kivi::account {

struct HttpReply {
    int status = 0;
    QByteArray body;
    QMap<QByteArray, QByteArray> headers;
    QString networkError;
    QNetworkReply::NetworkError networkCode = QNetworkReply::NoError;
    bool timedOut = false;
    QString host;
    QString path;

    bool hasResponse() const { return status > 0; }
};

class HttpTransport : public QObject {
    Q_OBJECT

public:
    // keepCookies is for the recovery flow only. Sign-in must not store or send any.
    explicit HttpTransport(int timeoutMs, bool keepCookies, QObject *parent = nullptr);

    void setUserAgent(const QByteArray &userAgent);
    void clearCookies();
    void abortAll();
    void finishOutstanding();
    void get(const QUrl &url, std::function<void(const HttpReply &)> callback);
    void postJson(const QUrl &url, const QJsonObject &body, std::function<void(const HttpReply &)> callback);

private:
    using Callback = std::function<void(const HttpReply &)>;
    void send(const QByteArray &method, const QUrl &url, const QByteArray &body, Callback callback);

    class CookieJar;

    QNetworkAccessManager m_network;
    CookieJar *m_jar = nullptr;
    QByteArray m_userAgent;
    int m_timeoutMs;
    bool m_keepCookies;
};

QUrl endpointUrl(const QUrl &base, const QString &path);

} // namespace kivi::account
