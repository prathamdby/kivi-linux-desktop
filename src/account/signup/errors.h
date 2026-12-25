#pragma once

#include "account/signup/auth_result.h"
#include "account/signup/http.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QString>

namespace Kivi::Account {

struct ClassifiedResponse {
    Presentation presentation = Presentation::Default;
    QString rayId;
};

ClassifiedResponse classifyResponse(const HttpReply &reply);
ResponseTrace traceOf(const HttpReply &reply, const QDateTime &nowUtc);
QString failureKindName(FailureKind kind);
QString presentationName(Presentation presentation);
QString snakeCase(const QString &pascal);

struct ParsedError {
    FailureKind kind = FailureKind::Generic;
    QString message;
    QString email;
    QString flowId;
};

ParsedError parseKratosError(const HttpReply &reply, const QString &fallback);
AuthResult failureFromReply(const HttpReply &reply, const QString &message, FailureKind kind,
                            Outcome outcome = Outcome::Failed);

class AccountText {
    Q_DECLARE_TR_FUNCTIONS(AccountText)

public:
    static QString presentationMessage(Presentation presentation, const QString &fallback);
    static QString userMessage(FailureKind kind);
    static QString orgUserMessage(const QString &code);
    static QString passwordSignInInvalidCredentials();
    static QString signInFailed();
    static QString signUpFailed();
    static QString googleFailed();
    static QString linkingFailed();
    static QString linkingClickFailed();
    static QString existingAccount();
    static QString verificationSendFailed();
    static QString verifiedSignInFailed();
    static QString wrongCode();
    static QString expiredCode();
    static QString verifyCodeFailed();
    static QString resendVerificationFailed();
    static QString sendResetFailed();
    static QString updatePasswordFailed();
    static QString updatePasswordConflict();
    static QString noRecoveryFlow();
    static QString noVerificationFlow();
    static QString noLinkingFlow();
};

} // namespace Kivi::Account
