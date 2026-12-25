#include "account/signup/sign_in_flow.h"

#include "account/signup/code_box.h"
#include "account/signup/errors.h"
#include "account/signup/password_rules.h"
#include "account/signup/support_mail.h"

#include <QDateTime>
#include <QLocale>

namespace {

// One Google click. Closing it, or replacing it, is what drops a late success.
class GoogleAttempt : public QObject {
public:
    enum class Kind { First, Replacement };
    enum class Life { Open, Closed };

    GoogleAttempt(Kind kind, QObject *parent) : QObject(parent), m_kind(kind) {}

    Kind kind() const { return m_kind; }
    Life life() const { return m_life; }
    void close() { m_life = Life::Closed; }

private:
    Kind m_kind;
    Life m_life = Life::Open;
};

GoogleAttempt *asAttempt(QObject *object) {
    return static_cast<GoogleAttempt *>(object);
}

bool googleCallMatches(QObject *current, QObject *given) {
    GoogleAttempt *attempt = asAttempt(current);
    if (!attempt || attempt->life() != GoogleAttempt::Life::Open)
        return false;
    if (given)
        return given == attempt;
    return attempt->kind() == GoogleAttempt::Kind::First;
}

} // namespace

namespace Kivi::Account {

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
    ++m_generation;
    m_busyWith = busyWith;
    m_deadline.start(timeoutMs);
    emit changed();
}

void SignInFlow::settle() {
    ++m_generation;
    m_deadline.stop();
    m_busyWith.clear();
    m_pending = Pending::None;
    m_awaitingCaller = false;
    emit changed();
}

// Drops replies that arrive after a later request or a cancel.
KratosRequests::Callback SignInFlow::guarded(Handler handler) {
    const int generation = m_generation;
    return [this, generation, handler = std::move(handler)](const AuthResult &result) {
        if (generation == m_generation)
            handler(result);
    };
}

void SignInFlow::expire() {
    if (m_pending == Pending::Password || m_pending == Pending::SignUp) {
        m_pending = Pending::WatchingVerification;
        m_requests.finishOutstanding();
        m_deadline.stop();
        m_busyWith.clear();
        if (m_step == QLatin1String("verification")) {
            emit changed();
            return;
        }
        AuthResult result = AuthResult::failure({});
        result.presentation = Presentation::Connection;
        showFailure(result);
        return;
    }
    m_requests.cancel();
    settle();
    AuthResult result = AuthResult::failure({});
    result.presentation = Presentation::Connection;
    showFailure(result);
}

void SignInFlow::cancelGoogle() {
    GoogleAttempt *attempt = asAttempt(m_googleAttempt);
    const bool alreadyClosed = !attempt || attempt->life() == GoogleAttempt::Life::Closed;
    if (m_googleState == QLatin1String("idle") && alreadyClosed)
        return;
    m_googleState = QStringLiteral("idle");
    m_googleRetry.stop();
    if (attempt && attempt->life() == GoogleAttempt::Life::Open)
        attempt->close();
    if (m_pending == Pending::Google) {
        m_pending = Pending::None;
        emit googleCancelRequested();
    }
    emit changed();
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
        m_awaitingCaller = true;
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
    if (m_pending == Pending::WatchingVerification) {
        if (result.outcome != Outcome::VerificationRequired)
            return;
        m_pending = Pending::None;
        enterVerification(result.email.isEmpty() ? m_email : result.email);
        return;
    }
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
    m_awaitingCaller = true;
    emit sessionReady(sessionToken);
}

void SignInFlow::enterVerification(const QString &email) {
    m_verificationEmail = email;
    clearMessage();
    enter(QStringLiteral("verification"));
    startCooldown(m_verificationResend);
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
    if (m_pending == Pending::Google) {
        if (!googleCallMatches(m_googleAttempt, googleAttempt))
            return;
        if (m_googleAttempt) {
            m_googleAttempt->deleteLater();
            m_googleAttempt = nullptr;
        }
        m_googleState = QStringLiteral("idle");
        m_googleRetry.stop();
        m_pending = Pending::None;
        if (ok)
            completeSignedIn();
        else if (!error.isEmpty())
            showError(error);
        else
            emit changed();
        return;
    }
    if (!m_awaitingCaller)
        return;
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
    showFailure(result);
}

void SignInFlow::emailCodeSent(bool ok, const QString &error) {
    if (!m_awaitingCaller || m_pending != Pending::EmailCode || m_busyWith != QLatin1String("sendingCode"))
        return;
    settle();
    if (ok) {
        enter(QStringLiteral("emailCode"));
        return;
    }
    showError(error.isEmpty() ? AccountText::signInFailed() : error);
}

void SignInFlow::requestGoogle() {
    if (busy() || m_googleState == QLatin1String("opening"))
        return;
    const bool replaced = m_googleAttempt != nullptr;
    cancelGoogle();
    if (m_googleAttempt) {
        m_googleAttempt->deleteLater();
        m_googleAttempt = nullptr;
    }
    m_googleAttempt = new GoogleAttempt(replaced ? GoogleAttempt::Kind::Replacement : GoogleAttempt::Kind::First, this);
    ++m_generation;
    clearMessage();
    m_pending = Pending::Google;
    m_googleState = QStringLiteral("opening");
    m_googleRetry.start();
    emit changed();
    emit googleRequested(m_googleAttempt);
}

void SignInFlow::requireGoogleLinking(const QString &flowId, QObject *googleAttempt) {
    if (m_pending != Pending::Google || !googleCallMatches(m_googleAttempt, googleAttempt))
        return;
    if (m_googleAttempt) {
        m_googleAttempt->deleteLater();
        m_googleAttempt = nullptr;
    }
    m_googleRetry.stop();
    m_googleState = QStringLiteral("idle");
    begin(QStringLiteral("linking"), m_config.stepTimeoutMs);
    m_requests.fetchLinkingFlow(flowId, guarded([this](const AuthResult &result) {
        settle();
        m_linkingEmail = QLocale::c().toLower(result.email);
        clearMessage();
        enter(QStringLiteral("linking"));
    }));
}

void SignInFlow::submitCode(const QString &code) {
    if (busy())
        return;
    const QString trimmed = code.trimmed();
    if (m_step == QLatin1String("verification") && !m_requests.hasVerification()) {
        showError(AccountText::noVerificationFlow());
        return;
    }
    if (m_step == QLatin1String("recoveryCode") && !m_requests.hasRecovery()) {
        showError(AccountText::noRecoveryFlow());
        return;
    }
    if (!codeIsComplete(trimmed)) {
        showError(tr("enter the 6-digit code"));
        return;
    }
    clearMessage();
    if (m_step == QLatin1String("emailCode")) {
        begin(QStringLiteral("verifying"), m_config.stepTimeoutMs);
        m_pending = Pending::EmailCode;
        m_awaitingCaller = true;
        emit emailCodeSubmitted(trimmed);
    } else if (m_step == QLatin1String("verification")) {
        begin(QStringLiteral("verifying"), m_config.chainedTimeoutMs);
        m_requests.submitVerificationCode(trimmed, guarded([this](const AuthResult &result) {
            if (result.outcome != Outcome::Success) {
                settle();
                showFailure(result);
                return;
            }
            if (m_password.isEmpty()) {
                settle();
                enter(QStringLiteral("signIn"));
                return;
            }
            m_pending = Pending::Verification;
            m_requests.signInWithPassword(m_email, m_password, guarded([this](const AuthResult &signIn) {
                if (signIn.outcome == Outcome::Success) {
                    handOver(signIn.sessionToken);
                    return;
                }
                settle();
                AuthResult failed = signIn;
                failed.errorMessage = AccountText::verifiedSignInFailed();
                showFailure(failed);
            }));
        }));
    } else if (m_step == QLatin1String("recoveryCode")) {
        begin(QStringLiteral("checking"), m_config.stepTimeoutMs);
        m_requests.submitRecoveryCode(trimmed, guarded([this](const AuthResult &result) {
            settle();
            if (result.outcome == Outcome::Success)
                enter(QStringLiteral("recoveryNewPassword"));
            else
                showFailure(result);
        }));
    }
}

void SignInFlow::resend() {
    if (busy())
        return;
    if (m_step == QLatin1String("recoveryCode")) {
        if (m_recoveryResend.isReady())
            startRecovery(m_recoveryEmail, m_forLinking);
        return;
    }
    if (m_step != QLatin1String("verification") || !m_verificationResend.isReady())
        return;
    begin(QStringLiteral("resending"), m_config.stepTimeoutMs);
    m_requests.resendVerification(m_verificationEmail, guarded([this](const AuthResult &result) {
        settle();
        if (result.outcome != Outcome::VerificationRequired) {
            showFailure(result);
            return;
        }
        startCooldown(m_verificationResend);
        show(tr("code resent"), QStringLiteral("status"));
    }));
}

void SignInFlow::forgotPassword(const QString &email) {
    if (busy())
        return;
    const QString trimmed = email.trimmed();
    if (!trimmed.contains(QLatin1Char('@'))) {
        showError(tr("enter your email above, then tap forgot password"));
        return;
    }
    m_email = trimmed;
    startRecovery(trimmed, false);
}

void SignInFlow::forgotLinkingPassword(const QString &email) {
    if (busy())
        return;
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty()) {
        showError(tr("enter your email first, then reset the password"));
        return;
    }
    m_linkingEmail = trimmed;
    startRecovery(trimmed, true);
}

void SignInFlow::startRecovery(const QString &email, bool forLinking) {
    cancelGoogle();
    clearMessage();
    begin(QStringLiteral("sendingReset"), m_config.stepTimeoutMs);
    m_requests.startRecovery(email, guarded([this, email, forLinking](const AuthResult &result) {
        settle();
        if (result.outcome != Outcome::Success) {
            showFailure(result);
            return;
        }
        m_forLinking = forLinking;
        m_recoveryEmail = email;
        m_resetConflict = false;
        enter(QStringLiteral("recoveryCode"));
        startCooldown(m_recoveryResend);
    }));
}

void SignInFlow::submitNewPassword(const QString &password, const QString &confirmation) {
    if (busy() || m_step != QLatin1String("recoveryNewPassword"))
        return;
    if (m_resetConflict) {
        startRecovery(m_recoveryEmail, m_forLinking);
        return;
    }
    editPassword(password);
    if (!m_requirements.value(QStringLiteral("valid")).toBool()) {
        showError(m_requirements.value(QStringLiteral("help")).toString());
        return;
    }
    if (password != confirmation) {
        showError(tr("passwords do not match"));
        return;
    }
    clearMessage();
    savePassword(password);
}

void SignInFlow::savePassword(const QString &password) {
    begin(QStringLiteral("saving"), m_forLinking ? m_config.chainedTimeoutMs : m_config.stepTimeoutMs);
    m_requests.setNewPassword(password, guarded([this, password](const AuthResult &result) {
        if (result.outcome != Outcome::Success) {
            settle();
            if (result.kind == FailureKind::SettingsConflict && !m_forLinking) {
                m_resetConflict = true;
                showFailure(AuthResult::failure(AccountText::updatePasswordConflict()));
                return;
            }
            showFailure(result);
            return;
        }
        if (!m_forLinking) {
            settle();
            show(tr("password updated — sign in with your new password"), QStringLiteral("status"));
            enter(QStringLiteral("signIn"));
            return;
        }
        m_pending = Pending::Linking;
        m_password = password;
        m_email = m_recoveryEmail;
        m_requests.completeLinking(m_recoveryEmail, password,
                                   guarded([this](const AuthResult &linked) { handleSignIn(linked); }));
    }));
}

void SignInFlow::link(const QString &email, const QString &password) {
    if (busy() || m_step != QLatin1String("linking"))
        return;
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty()) {
        showError(tr("enter the email of your existing account"));
        return;
    }
    if (password.isEmpty()) {
        showError(tr("Enter your password."));
        return;
    }
    clearMessage();
    m_linkingEmail = trimmed;
    m_email = trimmed;
    m_password = password;
    begin(QStringLiteral("linking"), m_config.chainedTimeoutMs);
    m_pending = Pending::Linking;
    m_requests.completeLinking(trimmed, password,
                               guarded([this](const AuthResult &result) { handleSignIn(result); }));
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
    return Kivi::Account::sanitizeCode(raw);
}

} // namespace Kivi::Account
