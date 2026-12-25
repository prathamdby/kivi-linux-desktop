#include "account/signup/errors.h"

namespace kivi::account {

QString AccountText::presentationMessage(Presentation presentation, const QString &fallback) {
    switch (presentation) {
    case Presentation::Connection:
        return tr("couldn't reach kivi — check your internet, then try again");
    case Presentation::RateLimited:
        return tr("Too many sign-in attempts. Wait a minute, then try again.");
    case Presentation::RegionUnavailable:
        return tr("Kivi sign-in isn't available in your region yet. If you're using a VPN or proxy, turn it off, then try again.");
    case Presentation::SecurityCheck:
        return tr("Your network was stopped by a security check. Try a different network.");
    case Presentation::ServiceUnavailable:
        return tr("Kivi sign-in is having trouble right now. Please try again in a bit.");
    case Presentation::Storage:
        return tr("Kivi couldn't save your sign-in on this PC. Free up some disk space or check that your user folder isn't read-only, then try again.");
    case Presentation::Default:
        break;
    }
    return fallback.isEmpty() ? tr("Sign-in failed. Please try again.") : fallback;
}

QString AccountText::userMessage(FailureKind kind) {
    switch (kind) {
    case FailureKind::InvalidCredentials:
        return tr("Check the details you entered and try again.");
    case FailureKind::PasswordRejected:
        return tr("This password has appeared in a known data breach. Please choose a different password.");
    case FailureKind::PasswordTooSimilar:
        return tr("This password is too close to your email address. Please choose one that doesn't contain your email name.");
    case FailureKind::EmailAliasRejected:
        return tr("Email addresses with a '+' can't be used. Please sign up with your main email address.");
    case FailureKind::CompanyEmailRequiresSso:
        return tr("This looks like a company email. Please use Continue with Google instead.");
    default:
        return {};
    }
}

QString AccountText::orgUserMessage(const QString &code) {
    if (code == QLatin1String("NOT_AN_ORG_MEMBER") || code == QLatin1String("WORKSPACE_ACCESS_DENIED"))
        return tr("We're still finishing setting up your account — please try again in a moment.");
    if (code == QLatin1String("IP_NOT_ALLOWED"))
        return tr("Your organization doesn't allow Kivi on this network. Try a different network, or ask your admin.");
    return {};
}

QString AccountText::passwordSignInInvalidCredentials() {
    return tr("That email and password don't match. Check them and try again.");
}

QString AccountText::signInFailed() {
    return tr("We couldn't complete sign-in. Please try again.");
}

QString AccountText::signUpFailed() {
    return tr("Couldn’t create your account. Please try again.");
}

QString AccountText::googleFailed() {
    return tr("Couldn’t complete Google sign-in. Please try again, or sign in with your email and password.");
}

QString AccountText::linkingFailed() {
    return tr("We couldn't link your Google account. Please try again.");
}

QString AccountText::linkingClickFailed() {
    return tr("We couldn't link your account. Please try again.");
}

QString AccountText::existingAccount() {
    return tr("An account with this email already exists. Sign in with your password.");
}

QString AccountText::verificationSendFailed() {
    return tr("We couldn't send a verification code. Please try signing in again.");
}

QString AccountText::verifiedSignInFailed() {
    return tr("Your email is verified, but we couldn't finish signing you in. Please sign in again.");
}

QString AccountText::wrongCode() {
    return tr("That code didn't work. Use the code from the most recent email, or tap resend code.");
}

QString AccountText::expiredCode() {
    return tr("That code has expired. Tap resend code to get a new one.");
}

QString AccountText::verifyCodeFailed() {
    return tr("We couldn't verify that code right now. Please try again.");
}

QString AccountText::resendVerificationFailed() {
    return tr("We couldn't send a new verification code. Please try again.");
}

QString AccountText::sendResetFailed() {
    return tr("We couldn't send a password reset code. Please try again.");
}

QString AccountText::updatePasswordFailed() {
    return tr("We couldn't update your password. Please try again.");
}

QString AccountText::updatePasswordConflict() {
    return tr("Couldn't update your password — this can happen if the reset link was already used. Request a fresh reset email and try again.");
}

QString AccountText::noRecoveryFlow() {
    return tr("Start password recovery again first.");
}

QString AccountText::noVerificationFlow() {
    return tr("Start sign-in again first.");
}

QString AccountText::noLinkingFlow() {
    return tr("Start Google sign-in again to link your account.");
}

} // namespace kivi::account
