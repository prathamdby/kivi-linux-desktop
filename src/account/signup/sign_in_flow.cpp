#include "account/signup/sign_in_flow.h"

#include "account/signup/code_box.h"
#include "account/signup/errors.h"
#include "account/signup/password_rules.h"
#include "account/signup/support_mail.h"

#include <QDateTime>

namespace kivi::account {

SignInFlow::SignInFlow(const SignInFlowConfig &config, QObject *parent)
    : QObject(parent), m_config(config), m_requests(config.kratosBase, config.requestTimeoutMs),
      m_verificationResend(config.resendCooldownMs), m_recoveryResend(config.resendCooldownMs) {
    m_requests.setUserAgent(config.userAgent);
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, &SignInFlow::expire);
    m_googleRetry.setSingleShot(true);
    m_googleRetry.setInterval(config.googleRetryMs);
    connect(&m_googleRetry, &QTimer::timeout, this, [this] {
        m_googleState = QStringLiteral("stillOpen");
        emit changed();
    });
    m_clock.setInterval(250);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        if (m_verificationResend.isReady() && m_recoveryResend.isReady())
            m_clock.stop();
        emit changed();
    });
    editPassword({});
}

QString SignInFlow::sentTo() const {
    if (m_step == QLatin1String("verification"))
        return m_verificationEmail;
    if (m_step == QLatin1String("emailCode"))
        return m_email;
    return m_recoveryEmail;
}

int SignInFlow::resendSeconds() const {
    return m_step == QLatin1String("verification") ? m_verificationResend.secondsLeft() : m_recoveryResend.secondsLeft();
}

void SignInFlow::reset() {
    cancelGoogle();
    settle();
    m_requests.reset();
    m_verificationResend.reset();
    m_recoveryResend.reset();
    m_clock.stop();
    m_creating = false;
    m_emailCodeMode = false;
    m_email.clear();
    m_password.clear();
    m_verificationEmail.clear();
    m_recoveryEmail.clear();
    m_linkingEmail.clear();
    m_forLinking = false;
    m_resetConflict = false;
    clearMessage();
    enter(QStringLiteral("signIn"));
}

void SignInFlow::begin(const QString &busyWith, int timeoutMs) {
    adoptRequest();
    m_busyWith = busyWith;
    m_deadline.start(timeoutMs);
    emit changed();
}

void SignInFlow::settle() {
    dropRequest();
    m_deadline.stop();
    m_busyWith.clear();
    m_pending = Pending::None;
    dropCaller();
    emit changed();
}

void SignInFlow::openFinish() {
    delete m_finish.data();
    m_finish = new QObject(this);
}

void SignInFlow::openCodeSend() {
    delete m_codeSend.data();
    m_codeSend = new QObject(this);
}

void SignInFlow::dropCaller() {
    delete m_finish.data();
    m_finish = nullptr;
    delete m_codeSend.data();
    m_codeSend = nullptr;
}

void SignInFlow::adoptRequest() {
    dropRequest();
    m_request = new QObject(this);
}

void SignInFlow::dropRequest() {
    delete m_request.data();
    m_request = nullptr;
}

// A later request, or this object's death, is what drops a late reply.
KratosRequests::Callback SignInFlow::guarded(Handler handler) {
    const QPointer<QObject> request = m_request;
    const QPointer<SignInFlow> self = this;
    return [self, request, handler = std::move(handler)](const AuthResult &result) {
        if (self && request)
            handler(result);
    };
}

void SignInFlow::expire() {
    const bool signingIn = m_pending == Pending::Password || m_pending == Pending::SignUp;
    dropRequest();
    if (signingIn)
        m_requests.finishOutstanding();
    else
        m_requests.cancel();
    if (signingIn && m_step == QLatin1String("verification")) {
        m_deadline.stop();
        m_busyWith.clear();
        m_pending = Pending::None;
        emit changed();
        return;
    }
    settle();
    AuthResult result = AuthResult::failure({});
    result.presentation = Presentation::Connection;
    showFailure(result);
}

void SignInFlow::clearMessage() {
    m_message.clear();
    m_messageKind.clear();
    m_supportUrl.clear();
    emit changed();
}

void SignInFlow::show(const QString &message, const QString &kind) {
    m_message = message;
    m_messageKind = kind;
    m_supportUrl.clear();
    emit changed();
}

void SignInFlow::showFailure(const AuthResult &result) {
    const QString shown = AccountText::presentationMessage(result.presentation, result.errorMessage);
    SupportReport report;
    report.result = result;
    report.shownMessage = shown;
    report.step = m_step == QLatin1String("emailCode") ? QStringLiteral("SignIn")
                                                       : m_step.left(1).toUpper() + m_step.mid(1);
    if (m_step == QLatin1String("verification"))
        report.accountEmail = m_verificationEmail;
    else if (m_step == QLatin1String("linking"))
        report.accountEmail = m_linkingEmail;
    else if (m_step.startsWith(QLatin1String("recovery")))
        report.accountEmail = m_recoveryEmail;
    else
        report.accountEmail = m_email;
    report.lastResponse = m_requests.lastResponse();
    report.hasLastResponse = report.lastResponse.isValid();
    report.appVersion = m_config.appVersion;
    report.osVersion = m_config.osVersion;
    report.nowUtc = QDateTime::currentDateTimeUtc();
    m_message = shown;
    m_messageKind = QStringLiteral("error");
    m_supportUrl = SupportMail::mailto(SupportMail::body(report));
    emit changed();
}

void SignInFlow::enter(const QString &step) {
    m_step = step;
    ++m_entry;
    emit changed();
}

void SignInFlow::toggleMode() {
    if (busy())
        return;
    m_creating = !m_creating;
    m_emailCodeMode = false;
    clearMessage();
}

void SignInFlow::toggleEmailCode() {
    if (busy() || m_creating)
        return;
    cancelGoogle();
    m_emailCodeMode = !m_emailCodeMode;
    clearMessage();
}

void SignInFlow::submit(const QString &name, const QString &email, const QString &password) {
    if (busy() || m_step != QLatin1String("signIn"))
        return;
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty()) {
        showError(tr("enter your email"));
        return;
    }
    if (!m_emailCodeMode) {
        if (password.isEmpty()) {
            showError(tr("enter your password"));
            return;
        }
        if (m_creating) {
            if (name.trimmed().isEmpty()) {
                showError(tr("enter your name"));
                return;
            }
            editPassword(password);
            if (!m_requirements.value(QStringLiteral("valid")).toBool()) {
                showError(m_requirements.value(QStringLiteral("help")).toString());
                return;
            }
        }
    }
    clearMessage();
    cancelGoogle();
    m_email = trimmed;
    if (m_emailCodeMode) {
        begin(QStringLiteral("sendingCode"), m_config.stepTimeoutMs);
        m_pending = Pending::EmailCode;
        openCodeSend();
        emit emailCodeRequested(trimmed);
        return;
    }
    m_password = password;
    if (m_creating) {
        begin(QStringLiteral("creating"), m_config.chainedTimeoutMs);
        m_pending = Pending::SignUp;
        m_requests.signUp(name.trimmed(), trimmed, password,
                          guarded([this](const AuthResult &result) { handleSignIn(result); }));
        return;
    }
    begin(QStringLiteral("signingIn"), m_config.stepTimeoutMs);
    m_pending = Pending::Password;
    m_requests.signInWithPassword(trimmed, password,
                                  guarded([this](const AuthResult &result) { handleSignIn(result); }));
}

void SignInFlow::handleSignIn(const AuthResult &result) {
    switch (result.outcome) {
    case Outcome::Success:
        handOver(result.sessionToken);
        return;
    case Outcome::VerificationRequired:
        settle();
        enterVerification(result.email);
        return;
    case Outcome::ExistingAccount:
        settle();
        m_password.clear();
        m_creating = false;
        show(tr("you already have an account with this email — press sign in below. if it isn't verified yet, we'll email you a code."),
             QStringLiteral("notice"));
        return;
    case Outcome::Failed:
    case Outcome::InvalidCode:
        settle();
        showFailure(result);
        return;
    }
}

void SignInFlow::handOver(const QString &sessionToken) {
    openFinish();
    emit sessionReady(sessionToken);
}

void SignInFlow::startCooldown(ResendCooldown &cooldown) {
    cooldown.start();
    m_clock.start();
    emit changed();
}

void SignInFlow::completeSignedIn() {
    reset();
    emit signedIn();
}

void SignInFlow::finishSignIn(bool ok, const QString &error, const QString &orgCode, QObject *googleAttempt) {
    if (googleAttempt && !googleAttemptMatches(googleAttempt))
        return;
    if (m_pending == Pending::Google) {
        if (!googleAttemptMatches(googleAttempt))
            return;
        finishGoogle(ok, error);
        return;
    }
    if (!m_finish)
        return;
    finishHandoff(ok, error, orgCode);
}

void SignInFlow::finishHandoff(bool ok, const QString &error, const QString &orgCode) {
    const Pending pending = m_pending;
    if (ok) {
        completeSignedIn();
        return;
    }
    settle();
    if (orgCode == QLatin1String("EMAIL_NOT_VERIFIED")
        && (pending == Pending::Password || pending == Pending::SignUp || pending == Pending::Linking)) {
        begin(pending == Pending::Linking ? QStringLiteral("linking") : QStringLiteral("signingIn"),
              m_config.chainedTimeoutMs);
        m_pending = pending;
        m_requests.beginVerification(pending == Pending::Linking ? m_linkingEmail : m_email, {},
                                     guarded([this](const AuthResult &result) { handleSignIn(result); }));
        return;
    }
    showFailure(handoffFailure(pending, error, orgCode));
}

AuthResult SignInFlow::handoffFailure(Pending pending, const QString &error, const QString &orgCode) const {
    QString message = AccountText::orgUserMessage(orgCode);
    if (message.isEmpty()) {
        switch (pending) {
        case Pending::SignUp: message = AccountText::signUpFailed(); break;
        case Pending::Verification: message = AccountText::verifiedSignInFailed(); break;
        case Pending::Linking: message = AccountText::linkingFailed(); break;
        case Pending::EmailCode: message = error.isEmpty() ? AccountText::signInFailed() : error; break;
        default: message = AccountText::signInFailed(); break;
        }
    }
    AuthResult result = AuthResult::failure(message);
    if (!orgCode.isEmpty())
        result.errorDetail = QStringLiteral("org_service: ") + orgCode;
    return result;
}

void SignInFlow::back() {
    if (busy())
        return;
    cancelGoogle();
    clearMessage();
    m_requests.reset();
    m_password.clear();
    m_creating = false;
    m_emailCodeMode = false;
    m_forLinking = false;
    m_resetConflict = false;
    m_linkingEmail.clear();
    enter(QStringLiteral("signIn"));
}

void SignInFlow::editPassword(const QString &password) {
    const PasswordRules rules = PasswordRules::evaluate(password);
    QString help;
    switch (rules.problem()) {
    case PasswordRules::Problem::None: help = tr("All met"); break;
    case PasswordRules::Problem::TooShort: help = tr("password must be at least 8 characters"); break;
    case PasswordRules::Problem::NoNumber: help = tr("password must contain at least 1 number"); break;
    case PasswordRules::Problem::NoMixedCase: help = tr("password must contain both lowercase and uppercase letters"); break;
    }
    m_requirements = QVariantMap{{QStringLiteral("length"), rules.longEnough},
                                 {QStringLiteral("number"), rules.hasNumber},
                                 {QStringLiteral("mixed"), rules.hasMixedCase},
                                 {QStringLiteral("valid"), rules.valid()},
                                 {QStringLiteral("help"), help}};
    emit changed();
}

QString SignInFlow::sanitizeCode(const QString &raw) const {
    return kivi::account::sanitizeCode(raw);
}

} // namespace kivi::account
