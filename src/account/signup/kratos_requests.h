#pragma once

#include "account/signup/auth_result.h"
#include "account/signup/http.h"
#include "core/timings.h"

#include <QJsonObject>
#include <QObject>
#include <QUrl>

#include <functional>

namespace kivi::account {

class KratosRequests : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const AuthResult &)>;

    explicit KratosRequests(const QUrl &kratosBase, int timeoutMs = Kivi::kTimings.signUp.request,
                            QObject *parent = nullptr);

    void setUserAgent(const QByteArray &userAgent);

    void signInWithPassword(const QString &email, const QString &password, Callback done);
    void signUp(const QString &name, const QString &email, const QString &password, Callback done);
    void resendVerification(const QString &email, Callback done);
    void submitVerificationCode(const QString &code, Callback done);
    void startRecovery(const QString &email, Callback done);
    void submitRecoveryCode(const QString &code, Callback done);
    void setNewPassword(const QString &password, Callback done);
    void fetchLinkingFlow(const QString &flowId, Callback done);
    void completeLinking(const QString &email, const QString &password, Callback done);
    void beginVerification(const QString &email, const QString &flowId, Callback done);

    bool hasVerification() const { return !m_verificationUrl.isEmpty(); }
    bool hasRecovery() const { return !m_recoveryUrl.isEmpty(); }
    ResponseTrace lastResponse() const { return m_lastResponse; }

    void cancel();
    void reset();

private:
    using ReplyCallback = std::function<void(const HttpReply &)>;

    QUrl url(const QString &path, const QString &value = {}) const;
    void get(HttpTransport &http, const QUrl &url, ReplyCallback done);
    void post(HttpTransport &http, const QUrl &url, const QJsonObject &body, ReplyCallback done);
    void startVerification(const QString &email, Callback done);
    void fetchVerificationIfSent(const QString &flowId, std::function<void(bool sent, bool reached)> done);
    void clearRecovery();
    void clearLinking();

    QUrl m_base;
    HttpTransport m_http;
    HttpTransport m_recovery;
    QString m_verificationUrl;
    QString m_recoveryUrl;
    QString m_recoveryCsrf;
    QString m_linkingUrl;
    QString m_linkingEmail;
    QString m_linkingCsrf;
    QJsonObject m_linkingHidden;
    ResponseTrace m_lastResponse;
};

} // namespace kivi::account
