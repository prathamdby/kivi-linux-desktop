#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

namespace Kivi::Account {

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
    explicit HttpTransport(int timeoutMs = 60000, QObject *parent = nullptr);

    void setUserAgent(const QByteArray &userAgent);
    void clearCookies();
    void abortAll();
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
};

QUrl endpointUrl(const QUrl &base, const QString &path);

} // namespace Kivi::Account
