#include "account/signup/kratos_detail.h"

namespace kivi::account {

void KratosRequests::startVerification(const QString &email, Callback done) {
    get(m_http, url(QStringLiteral("self-service/verification/api")), [this, email, done](const HttpReply &flow) {
        const QJsonObject object = objectOf(flow);
        const QString action = actionOf(object);
        if (object.value(QStringLiteral("id")).toString().isEmpty() || action.isEmpty() || !expiryOf(object).isValid()) {
            done(unusable(flow, AccountText::resendVerificationFailed()));
            return;
        }
        const QJsonObject body{{QStringLiteral("method"), QStringLiteral("code")}, {QStringLiteral("email"), email}};
        post(m_http, QUrl(action), body, [this, email, action, done](const HttpReply &reply) {
            if (reply.status != 200) {
                done(unusable(reply, AccountText::resendVerificationFailed()));
                return;
            }
            m_verificationUrl = action;
            AuthResult result = AuthResult::success();
            result.outcome = Outcome::VerificationRequired;
            result.email = email;
            done(result);
        });
    });
}

void KratosRequests::fetchVerificationIfSent(const QString &flowId,
                                             std::function<void(bool sent, bool reached, bool cancelled)> done) {
    get(m_http, url(QStringLiteral("self-service/verification/flows?id="), flowId), [this, done](const HttpReply &reply) {
        const QJsonObject object = objectOf(reply);
        const QString state = object.value(QStringLiteral("state")).toString();
        const QString action = actionOf(object);
        const bool sent = !state.isEmpty() && state != QLatin1String("choose_method") && !action.isEmpty()
                          && expiryOf(object) > QDateTime::currentDateTimeUtc();
        if (sent)
            m_verificationUrl = action;
        const bool cancelled = reply.networkCode == QNetworkReply::OperationCanceledError && !reply.timedOut;
        done(sent, reply.hasResponse(), cancelled);
    });
}

// Reuses the flow Kratos already mailed, else sends a code; when neither works
// a known flow still takes the code.
void KratosRequests::beginVerification(const QString &email, const QString &flowId, Callback done) {
    AuthResult shown = AuthResult::success();
    shown.outcome = Outcome::VerificationRequired;
    shown.email = email;
    if (flowId.isEmpty()) {
        startVerification(email, [done](const AuthResult &started) {
            AuthResult result = started;
            if (result.outcome != Outcome::VerificationRequired)
                result.errorMessage = AccountText::verificationSendFailed();
            done(result);
        });
        return;
    }
    const QString known = url(QStringLiteral("self-service/verification?flow="), flowId).toString();
    fetchVerificationIfSent(flowId, [this, email, known, shown, done](bool sent, bool reached, bool cancelled) {
        if (sent) {
            done(shown);
            return;
        }
        if (cancelled) {
            done(AuthResult::failure({}));
            return;
        }
        if (!reached) {
            m_verificationUrl = known;
            done(shown);
            return;
        }
        startVerification(email, [this, known, shown, done](const AuthResult &started) {
            if (started.outcome != Outcome::VerificationRequired)
                m_verificationUrl = known;
            done(shown);
        });
    });
}

void KratosRequests::resendVerification(const QString &email, Callback done) {
    startVerification(email, std::move(done));
}

void KratosRequests::submitVerificationCode(const QString &code, Callback done) {
    const QJsonObject body{{QStringLiteral("method"), QStringLiteral("code")}, {QStringLiteral("code"), code}};
    post(m_http, QUrl(m_verificationUrl), body, [this, done](const HttpReply &reply) {
        if (!reply.hasResponse() || reply.status >= 500) {
            done(unusable(reply, AccountText::verifyCodeFailed()));
            return;
        }
        if (!QJsonDocument::fromJson(reply.body).isObject()) {
            done(unusable(reply, AccountText::signInFailed()));
            return;
        }
        if (passed(objectOf(reply))) {
            m_verificationUrl.clear();
            done(AuthResult::success());
            return;
        }
        if (reply.status == 410) {
            done(failureFromReply(reply, AccountText::expiredCode(), FailureKind::CodeExpired, Outcome::InvalidCode));
            return;
        }
        const FailureKind kind = reply.status == 400
                                     ? parseKratosError(reply, QStringLiteral("Invalid or expired verification code")).kind
                                     : FailureKind::Generic;
        AuthResult result = failureFromReply(reply, AccountText::wrongCode(), kind, Outcome::InvalidCode);
        if (reply.status != 400) {
            result.errorDetail.clear();
            result.failureReason = QStringLiteral("VerificationIncomplete");
        }
        done(result);
    });
}

} // namespace kivi::account
