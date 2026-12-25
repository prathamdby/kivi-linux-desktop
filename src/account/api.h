#pragma once

#include "core/endpoints.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <functional>

// JSON client for Kivi's REST service. It uses the authenticated org bearer
// from AuthClient and retries once after refreshing a rejected token.
class KiviApi : public QObject {
    Q_OBJECT

public:
    using BearerCallback = std::function<void(bool ok, const QString &bearer, const QString &error)>;
    using BearerFetcher = std::function<void(BearerCallback callback)>;
    using Callback = std::function<void(bool ok, int status, const QJsonObject &json, const QString &error)>;
    using DocumentCallback = std::function<void(bool ok, int status, const QJsonDocument &document,
                                                const QString &error)>;

    explicit KiviApi(BearerFetcher bearer, BearerFetcher refresh, QObject *parent = nullptr);

    void setBaseUrl(const QUrl &baseUrl);
    QUrl baseUrl() const { return m_baseUrl; }

    void get(const QString &path, Callback callback);
    void getDocument(const QString &path, DocumentCallback callback);
    void post(const QString &path, const QJsonObject &body, Callback callback);
    void patch(const QString &path, const QJsonObject &body, Callback callback);
    void put(const QString &path, const QJsonObject &body, Callback callback);
    void del(const QString &path, Callback callback);

private:
    void send(const QByteArray &method, const QString &path, const QByteArray &body, bool retried,
              Callback callback);
    void sendDocument(const QByteArray &method, const QString &path, const QByteArray &body, bool retried,
                      DocumentCallback callback);
    void sendWithBearerDocument(const QByteArray &method, const QString &path, const QByteArray &body,
                                const QString &bearer, bool retried, DocumentCallback callback);
    QUrl urlFor(const QString &path) const;

    QNetworkAccessManager m_network;
    BearerFetcher m_bearer;
    BearerFetcher m_refresh;
    QUrl m_baseUrl = QUrl(Kivi::kEndpoints.rest);
};
