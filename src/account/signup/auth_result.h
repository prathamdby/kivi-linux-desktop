#pragma once

#include <QDateTime>
#include <QString>

namespace kivi::account {

enum class Outcome {
    Success,
    VerificationRequired,
    ExistingAccount,
    Failed,
    InvalidCode,
};

enum class Presentation {
    Default,
    Connection,
    ServiceUnavailable,
    RateLimited,
    RegionUnavailable,
    SecurityCheck,
    Storage,
};

enum class FailureKind {
    Generic,
    InvalidCredentials,
    SettingsConflict,
    PasswordRejected,
    EmailVerificationRequired,
    ServiceUnavailable,
    PasswordTooSimilar,
    EmailAliasRejected,
    CompanyEmailRequiresSso,
    CodeExpired,
    Network,
};

struct ResponseTrace {
    QString host;
    QString path;
    int status = 0;
    QString rayId;
    QDateTime atUtc;

    bool isValid() const { return status > 0 && !host.isEmpty(); }
};

struct AuthResult {
    Outcome outcome = Outcome::Failed;
    QString errorMessage;
    Presentation presentation = Presentation::Default;
    int statusCode = 0;
    QString rayId;
    QString errorDetail;
    QString failureReason;
    FailureKind kind = FailureKind::Generic;
    QString sessionToken;
    QString email;

    static AuthResult success(const QString &sessionToken = {}) {
        AuthResult result;
        result.outcome = Outcome::Success;
        result.sessionToken = sessionToken;
        return result;
    }

    static AuthResult failure(const QString &message, Outcome outcome = Outcome::Failed) {
        AuthResult result;
        result.outcome = outcome;
        result.errorMessage = message;
        return result;
    }
};

} // namespace kivi::account
