#pragma once

#include "account/signup/auth_result.h"
#include "account/signup/cooldown.h"
#include "account/signup/kratos_requests.h"
#include "core/timings.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace kivi::account {

struct SignInFlowConfig {
    QUrl kratosBase;
    QByteArray userAgent;
    QString appVersion;
    QString osVersion;
    int requestTimeoutMs = Kivi::kTimings.signUp.request;
    int stepTimeoutMs = Kivi::kTimings.signUp.step;
    int chainedTimeoutMs = Kivi::kTimings.signUp.chained;
    int googleRetryMs = Kivi::kTimings.signUp.googleRetry;
    int resendCooldownMs = Kivi::kTimings.signUp.resend;
};

// The sign-in screens' state. Password, registration, verification, recovery and
// linking talk to Kratos here; Google, the email code and turning a session token
// into a signed-in account belong to whoever listens to the signals.
class SignInFlow : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(bool creating READ creating NOTIFY changed)
    Q_PROPERTY(bool emailCodeMode READ emailCodeMode NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString busyWith READ busyWith NOTIFY changed)
    Q_PROPERTY(QString googleState READ googleState NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString messageKind READ messageKind NOTIFY changed)
    Q_PROPERTY(QString supportUrl READ supportUrl NOTIFY changed)
    Q_PROPERTY(QString sentTo READ sentTo NOTIFY changed)
    Q_PROPERTY(QString linkingEmail READ linkingEmail NOTIFY changed)
    Q_PROPERTY(bool forLinking READ forLinking NOTIFY changed)
    Q_PROPERTY(bool resetConflict READ resetConflict NOTIFY changed)
    Q_PROPERTY(int resendSeconds READ resendSeconds NOTIFY changed)
    Q_PROPERTY(int entry READ entry NOTIFY changed)
    Q_PROPERTY(QVariantMap requirements READ requirements NOTIFY changed)

public:
    explicit SignInFlow(const SignInFlowConfig &config, QObject *parent = nullptr);

    QString step() const { return m_step; }
    bool creating() const { return m_creating; }
    bool emailCodeMode() const { return m_emailCodeMode; }
    bool busy() const { return !m_busyWith.isEmpty(); }
    QString busyWith() const { return m_busyWith; }
    QString googleState() const { return m_googleState; }
    QString message() const { return m_message; }
    QString messageKind() const { return m_messageKind; }
    QString supportUrl() const { return m_supportUrl; }
    QString sentTo() const;
    QString linkingEmail() const { return m_linkingEmail; }
    bool forLinking() const { return m_forLinking; }
    bool resetConflict() const { return m_resetConflict; }
    int resendSeconds() const;
    int entry() const { return m_entry; }
    QVariantMap requirements() const { return m_requirements; }
    bool verificationOpen() const { return m_requests.hasVerification(); }

    Q_INVOKABLE void reset();
    Q_INVOKABLE void toggleMode();
    Q_INVOKABLE void toggleEmailCode();
    Q_INVOKABLE void submit(const QString &name, const QString &email, const QString &password);
    Q_INVOKABLE void requestGoogle();
    Q_INVOKABLE void submitCode(const QString &code);
    Q_INVOKABLE void resend();
    Q_INVOKABLE void forgotPassword(const QString &email);
    Q_INVOKABLE void forgotLinkingPassword(const QString &email);
    Q_INVOKABLE void submitNewPassword(const QString &password, const QString &confirmation);
    Q_INVOKABLE void link(const QString &email, const QString &password);
    Q_INVOKABLE void back();
    Q_INVOKABLE void editPassword(const QString &password);
    Q_INVOKABLE QString sanitizeCode(const QString &raw) const;

    // A Google result counts only while that attempt is still open. A bare call
    // finishes the still-open first attempt, or the sign-in handoff if one is open.
    Q_INVOKABLE void finishSignIn(bool ok, const QString &error = {}, const QString &orgCode = {},
                                  QObject *googleAttempt = nullptr);
    Q_INVOKABLE void emailCodeSent(bool ok, const QString &error = {});
    Q_INVOKABLE void requireGoogleLinking(const QString &flowId, QObject *googleAttempt = nullptr);

signals:
    void changed();
    void sessionReady(const QString &sessionToken);
    void googleRequested(QObject *attempt);
    void googleCancelRequested();
    void emailCodeRequested(const QString &email);
    void emailCodeSubmitted(const QString &code);
    void signedIn();

private:
    enum class Pending { None, Password, SignUp, Verification, Linking, Google, EmailCode };
    using Handler = std::function<void(const AuthResult &)>;

    void begin(const QString &busyWith, int timeoutMs);
    void settle();
    KratosRequests::Callback guarded(Handler handler);
    void cancelGoogle();
    void clearMessage();
    void show(const QString &message, const QString &kind);
    void showError(const QString &message) { show(message, QStringLiteral("error")); }
    void showFailure(const AuthResult &result);
    void enter(const QString &step);
    void handleSignIn(const AuthResult &result);
    void handOver(const QString &sessionToken);
    void enterVerification(const QString &email);
    void startRecovery(const QString &email, bool forLinking);
    void savePassword(const QString &password);
    void completeSignedIn();
    void openFinish();
    void openCodeSend();
    void dropCaller();
    void adoptRequest();
    void dropRequest();
    void finishGoogle(bool ok, const QString &error);
    void finishHandoff(bool ok, const QString &error, const QString &orgCode);
    AuthResult handoffFailure(Pending pending, const QString &error, const QString &orgCode) const;
    bool googleAttemptMatches(QObject *given) const;
    void startCooldown(ResendCooldown &cooldown);
    void expire();
    void submitEmailCode(const QString &code);
    void submitVerificationCode(const QString &code);
    void submitRecoveryCode(const QString &code);

    SignInFlowConfig m_config;
    KratosRequests m_requests;
    ResendCooldown m_verificationResend;
    ResendCooldown m_recoveryResend;
    QTimer m_deadline;
    QTimer m_googleRetry;
    QTimer m_clock;
    QPointer<QObject> m_request;
    QObject *m_googleAttempt = nullptr;
    Pending m_pending = Pending::None;
    QPointer<QObject> m_finish;
    QPointer<QObject> m_codeSend;

    QString m_step = QStringLiteral("signIn");
    bool m_creating = false;
    bool m_emailCodeMode = false;
    QString m_busyWith;
    QString m_googleState = QStringLiteral("idle");
    QString m_message;
    QString m_messageKind;
    QString m_supportUrl;
    QString m_email;
    QString m_password;
    QString m_verificationEmail;
    QString m_recoveryEmail;
    QString m_linkingEmail;
    bool m_forLinking = false;
    bool m_resetConflict = false;
    int m_entry = 0;
    QVariantMap m_requirements;
};

} // namespace kivi::account
