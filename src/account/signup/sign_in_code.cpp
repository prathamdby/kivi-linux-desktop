#include "account/signup/sign_in_flow.h"

#include "account/signup/code_box.h"
#include "account/signup/errors.h"

namespace kivi::account {

void SignInFlow::enterVerification(const QString &email) {
    m_verificationEmail = email;
    clearMessage();
    enter(QStringLiteral("verification"));
    startCooldown(m_verificationResend);
}

void SignInFlow::emailCodeSent(bool ok, const QString &error) {
    if (!m_codeSend || m_pending != Pending::EmailCode || m_busyWith != QLatin1String("sendingCode"))
        return;
    settle();
    if (ok) {
        enter(QStringLiteral("emailCode"));
        return;
    }
    showError(error.isEmpty() ? AccountText::signInFailed() : error);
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
        openFinish();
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

} // namespace kivi::account
