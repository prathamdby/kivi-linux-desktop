#include "account/signup/kratos_detail.h"

namespace kivi::account {

void KratosRequests::startRecovery(const QString &email, Callback done) {
    m_recovery.clearCookies();
    get(m_recovery, url(QStringLiteral("self-service/recovery/browser")), [this, email, done](const HttpReply &flow) {
        const QJsonObject object = objectOf(flow);
        const QString action = actionOf(object);
        if (action.isEmpty()) {
            done(unusable(flow, AccountText::sendResetFailed()));
            return;
        }
        QJsonObject body{{QStringLiteral("method"), QStringLiteral("code")}, {QStringLiteral("email"), email}};
        addCsrf(body, csrfTokenOf(object));
        post(m_recovery, QUrl(action), body, [this, done](const HttpReply &reply) {
            const QJsonObject sent = objectOf(reply);
            const QString next = actionOf(sent);
            if (sent.value(QStringLiteral("state")).toString() == QLatin1String("sent_email") && !next.isEmpty()) {
                m_recoveryUrl = next;
                m_recoveryCsrf = csrfTokenOf(sent);
                done(AuthResult::success());
                return;
            }
            const ParsedError error = parseKratosError(reply, QStringLiteral("Could not send recovery code"));
            done(failureFromReply(reply, AccountText::sendResetFailed(), error.kind));
        });
    });
}

void KratosRequests::submitRecoveryCode(const QString &code, Callback done) {
    QJsonObject body{{QStringLiteral("method"), QStringLiteral("code")}, {QStringLiteral("code"), code}};
    addCsrf(body, m_recoveryCsrf);
    post(m_recovery, QUrl(m_recoveryUrl), body, [done](const HttpReply &reply) {
        if (!reply.hasResponse() || !QJsonDocument::fromJson(reply.body).isObject()) {
            done(unusable(reply, AccountText::verifyCodeFailed()));
            return;
        }
        const QJsonObject object = objectOf(reply);
        const QUrl redirect(object.value(QStringLiteral("redirect_browser_to")).toString());
        if (passed(object)
            || (reply.status == 422 && !redirect.isRelative()
                && redirect.path().split(QLatin1Char('/')).contains(QStringLiteral("settings")))) {
            done(AuthResult::success());
            return;
        }
        if (reply.status == 410) {
            done(failureFromReply(reply, AccountText::expiredCode(), FailureKind::CodeExpired, Outcome::InvalidCode));
            return;
        }
        const ParsedError error = parseKratosError(reply, QStringLiteral("Invalid or expired recovery code"));
        if (error.kind == FailureKind::InvalidCredentials) {
            done(failureFromReply(reply, AccountText::wrongCode(), error.kind, Outcome::InvalidCode));
            return;
        }
        done(failureFromReply(reply, AccountText::verifyCodeFailed(), error.kind));
    });
}

void KratosRequests::setNewPassword(const QString &password, Callback done) {
    get(m_recovery, url(QStringLiteral("self-service/settings/browser")), [this, password, done](const HttpReply &flow) {
        const QJsonObject object = objectOf(flow);
        const QString action = actionOf(object);
        if (flow.status != 200 || action.isEmpty()) {
            done(unusable(flow, AccountText::updatePasswordFailed()));
            return;
        }
        QJsonObject body{{QStringLiteral("method"), QStringLiteral("password")}, {QStringLiteral("password"), password}};
        addCsrf(body, csrfTokenOf(object));
        post(m_recovery, QUrl(action), body, [this, done](const HttpReply &reply) {
            if (reply.status == 200) {
                clearRecovery();
                done(AuthResult::success());
                return;
            }
            const ParsedError error = parseKratosError(reply, QStringLiteral("Failed to set new password"));
            const bool own = error.kind == FailureKind::PasswordRejected || error.kind == FailureKind::PasswordTooSimilar;
            done(failureFromReply(reply, own ? AccountText::userMessage(error.kind) : AccountText::updatePasswordFailed(),
                                  error.kind));
        });
    });
}

void KratosRequests::fetchLinkingFlow(const QString &flowId, Callback done) {
    clearLinking();
    get(m_http, url(QStringLiteral("self-service/login/flows?id="), flowId), [this, done](const HttpReply &reply) {
        const QJsonObject object = objectOf(reply);
        const QString action = actionOf(object);
        if (reply.status != 200 || action.isEmpty()) {
            done(unusable(reply, AccountText::noLinkingFlow()));
            return;
        }
        m_linkingUrl = action;
        m_linkingCsrf = csrfTokenOf(object);
        for (const QJsonValue &node : object.value(QStringLiteral("ui")).toObject().value(QStringLiteral("nodes")).toArray()) {
            const QJsonObject attributes = node.toObject().value(QStringLiteral("attributes")).toObject();
            const QString name = attributes.value(QStringLiteral("name")).toString();
            const QString value = attributes.value(QStringLiteral("value")).toString();
            if (name.isEmpty())
                continue;
            if (m_linkingEmail.isEmpty()
                && (name == QLatin1String("identifier") || name == QLatin1String("traits.email")))
                m_linkingEmail = value;
            if (attributes.value(QStringLiteral("type")).toString() == QLatin1String("hidden")
                && name != QLatin1String("method") && name != QLatin1String("csrf_token")
                && attributes.value(QStringLiteral("value")).isString())
                m_linkingHidden.insert(name, value);
        }
        if (m_linkingEmail.isEmpty())
            m_linkingEmail = emailInMessages(object);
        AuthResult result = AuthResult::success();
        result.email = m_linkingEmail;
        done(result);
    });
}

void KratosRequests::completeLinking(const QString &email, const QString &password, Callback done) {
    if (m_linkingUrl.isEmpty()) {
        done(AuthResult::failure(AccountText::noLinkingFlow()));
        return;
    }
    const QString target = email.trimmed().isEmpty() ? m_linkingEmail : email.trimmed();
    QJsonObject body{{QStringLiteral("method"), QStringLiteral("password")},
                     {QStringLiteral("identifier"), target},
                     {QStringLiteral("password"), password}};
    addCsrf(body, m_linkingCsrf);
    for (auto it = m_linkingHidden.constBegin(); it != m_linkingHidden.constEnd(); ++it)
        body.insert(it.key(), it.value());
    post(m_http, QUrl(m_linkingUrl), body, [this, target, done](const HttpReply &reply) {
        QString token = sessionTokenOf(reply);
        if (token.isEmpty() && reply.status == 200) {
            for (const QJsonValue &entry : objectOf(reply).value(QStringLiteral("continue_with")).toArray()) {
                const QJsonObject next = entry.toObject();
                if (next.value(QStringLiteral("action")).toString() == QLatin1String("set_ory_session_token"))
                    token = next.value(QStringLiteral("ory_session_token")).toObject().value(QStringLiteral("value")).toString();
            }
        }
        if (!token.isEmpty()) {
            clearLinking();
            done(AuthResult::success(token));
            return;
        }
        const ParsedError error = parseKratosError(reply, QStringLiteral("Account linking failed"));
        if (error.kind == FailureKind::EmailVerificationRequired) {
            clearLinking();
            beginVerification(target, error.flowId, done);
            return;
        }
        QString message = AccountText::userMessage(error.kind);
        if (message.isEmpty())
            message = AccountText::linkingFailed();
        done(failureFromReply(reply, message, error.kind));
    });
}

} // namespace kivi::account
