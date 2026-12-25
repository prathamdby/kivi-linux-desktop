#pragma once

#include "core/timings.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

// URL builders and callback parsing for Kivi's official browser sign-in:
// Kratos login flow -> Google OIDC -> kivi.sarvam.ai landing -> loopback
// callback -> token exchange.
namespace KiviAuth {
QString percentEncode(const QString &value);
QString loginFlowUrl(const QString &returnTo);
QString googleStartUrl(const QString &redirectUrl);
QString tokenExchangeUrl(const QString &initCode, const QString &returnToCode);
void parseOAuthCallback(const QUrl &url, QString *code, QString *error, QString *flow);
}

class QTcpServer;
class QTcpSocket;
class QTimer;

// Signs in to Sarvam's official account service (Ory Kratos), then exchanges
// the Kratos session for the org JWT that Kivi's dictation service accepts.
class AuthClient : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(bool ok, const QString &error)>;
    using BearerCallback = std::function<void(bool ok, const QString &bearer, const QString &error)>;

    explicit AuthClient(QObject *parent = nullptr, const QString &credentialsFile = {});

    bool signedIn() const { return !m_sessionToken.isEmpty(); }
    QString email() const { return m_email; }
    QString name() const { return m_name; }
    QString userId() const { return m_userId; }
    QString orgId() const { return m_orgId; }
    QString workspaceId() const { return m_workspaceId; }
    bool secretsCleared() const;

    bool loadSaved();
    // Official Kivi sign-in: Google OAuth through the Kivi hosted landing page.
    void signInWithGoogle(Callback callback);
    void cancelGoogleSignIn();
    bool googleSignInPending() const { return m_googleActive; }

    void requestEmailOtp(const QString &email, Callback callback);
    void submitEmailOtp(const QString &code, Callback callback);
    void signInWithPassword(const QString &email, const QString &password, Callback callback);
    void signOut();
    void currentBearer(BearerCallback callback);
    void forceRefreshBearer(BearerCallback callback);

signals:
    void signedInChanged();
    void tenantChanged();

private:
    struct FlowInfo {
        QString id;
        QString actionUrl;
        QString exchangeCode;
    };
    struct HttpResponse {
        bool ok = false;
        int status = 0;
        QJsonObject json;
        QByteArray raw;
        QString error;
    };
    using HttpCallback = std::function<void(const HttpResponse &)>;
    using FlowCallback = std::function<void(bool ok, const FlowInfo &flow, const QString &error)>;

    void request(const QByteArray &method, const QString &url, const QByteArray &body,
                 const QList<QPair<QByteArray, QByteArray>> &headers, HttpCallback callback,
                 int timeoutMs = Kivi::kTimings.account.request);
    void startLoginFlow(FlowCallback callback);
    void completeLogin(const QString &sessionToken, Callback callback);
    void mintOrgJwt(const QString &sessionToken, const QJsonObject &tenant, BearerCallback callback,
                    int attempt = 0);
    bool save() const;
    void clear();
    QString secretKey() const;
    bool useKeyring() const;
    void applyOrgJwtClaims(const QString &jwt);

    bool googleCurrent(int generation) const;
    void finishGoogle(int generation, bool ok, const QString &error);
    void failGoogle(int generation, const QString &error);
    void onGoogleConnection(int generation);
    void readGoogleHttp(QTcpSocket *socket, const std::shared_ptr<QByteArray> &buffer,
                        const std::shared_ptr<bool> &handled, int generation);
    void handleGoogleCallback(int generation, const QString &code, const QString &error, const QString &flow);

    QNetworkAccessManager m_network;
    QString m_credentialsFile;
    QString m_sessionToken;
    QString m_orgJwt;
    QDateTime m_orgJwtExpires;
    QString m_email;
    QString m_name;
    QString m_userId;
    QString m_orgId;
    QString m_workspaceId;
    FlowInfo m_otpFlow;
    QString m_otpEmail;
    int m_googleGeneration = 0;
    bool m_googleActive = false;
    bool m_googleCallbackReceived = false;
    Callback m_googleCallback;
    QString m_googleInitCode;
    QDateTime m_googleIssuedAt;
    QTcpServer *m_googleServer = nullptr;
    QTimer *m_googleTimeout = nullptr;
};
