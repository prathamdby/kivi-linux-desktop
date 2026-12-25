#include "account/signup/sign_in_flow.h"

#include "account/signup/errors.h"

namespace kivi::account {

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

} // namespace kivi::account
