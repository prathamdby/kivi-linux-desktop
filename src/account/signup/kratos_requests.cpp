#include "account/signup/kratos_requests.h"

#include "account/signup/errors.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>

namespace Kivi::Account {

namespace {

QJsonObject objectOf(const HttpReply &reply) {
    return QJsonDocument::fromJson(reply.body).object();
}

QString actionOf(const QJsonObject &flow) {
    return flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
}

QString sessionTokenOf(const HttpReply &reply) {
    return reply.status == 200 ? objectOf(reply).value(QStringLiteral("session_token")).toString() : QString();
}

QString csrfTokenOf(const QJsonObject &flow) {
    for (const QJsonValue &node : flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject attributes = node.toObject().value(QStringLiteral("attributes")).toObject();
        if (attributes.value(QStringLiteral("name")).toString() == QLatin1String("csrf_token"))
            return attributes.value(QStringLiteral("value")).toString();
    }
    return {};
}

void addCsrf(QJsonObject &body, const QString &token) {
    if (!token.isEmpty())
        body.insert(QStringLiteral("csrf_token"), token);
}

bool passed(const QJsonObject &flow) {
    return flow.value(QStringLiteral("state")).toString() == QLatin1String("passed_challenge");
}

QDateTime expiryOf(const QJsonObject &flow) {
    const QString text = flow.value(QStringLiteral("expires_at")).toString();
    const QDateTime time = QDateTime::fromString(text, Qt::ISODateWithMs);
    return time.isValid() ? time : QDateTime::fromString(text, Qt::ISODate);
}

QString emailInMessages(const QJsonObject &flow) {
    static const QRegularExpression pattern(QStringLiteral("[A-Z0-9a-z._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}"));
    for (const QJsonValue &message : flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("messages")).toArray()) {
        const QRegularExpressionMatch match = pattern.match(message.toObject().value(QStringLiteral("text")).toString());
        if (match.hasMatch())
            return match.captured();
    }
    return {};
}

// A reply that is not JSON, or lacks what the flow needs, shows the step's own message.
AuthResult unusable(const HttpReply &reply, const QString &message) {
    return failureFromReply(reply, message, reply.status >= 500 ? FailureKind::ServiceUnavailable : FailureKind::Generic);
}

} // namespace

KratosRequests::KratosRequests(const QUrl &kratosBase, int timeoutMs, QObject *parent)
    : QObject(parent), m_base(kratosBase), m_http(timeoutMs, false, this), m_recovery(timeoutMs, true, this) {}

void KratosRequests::setUserAgent(const QByteArray &userAgent) {
    m_http.setUserAgent(userAgent);
    m_recovery.setUserAgent(userAgent);
}

QUrl KratosRequests::url(const QString &path, const QString &value) const {
    return endpointUrl(m_base, path + QString::fromLatin1(QUrl::toPercentEncoding(value)));
}

void KratosRequests::get(HttpTransport &http, const QUrl &url, ReplyCallback done) {
    http.get(url, [this, done = std::move(done)](const HttpReply &reply) {
        if (reply.hasResponse())
            m_lastResponse = traceOf(reply, QDateTime::currentDateTimeUtc());
        done(reply);
    });
}

void KratosRequests::post(HttpTransport &http, const QUrl &url, const QJsonObject &body, ReplyCallback done) {
    http.postJson(url, body, [this, done = std::move(done)](const HttpReply &reply) {
        if (reply.hasResponse())
            m_lastResponse = traceOf(reply, QDateTime::currentDateTimeUtc());
        done(reply);
    });
}

void KratosRequests::cancel() {
    m_http.abortAll();
    m_recovery.abortAll();
}

void KratosRequests::finishOutstanding() {
    m_http.finishOutstanding();
    m_recovery.finishOutstanding();
}

void KratosRequests::reset() {
    cancel();
    m_verificationUrl.clear();
    clearRecovery();
    clearLinking();
}

void KratosRequests::clearRecovery() {
    m_recoveryUrl.clear();
    m_recoveryCsrf.clear();
    m_recovery.clearCookies();
}

void KratosRequests::clearLinking() {
    m_linkingUrl.clear();
    m_linkingEmail.clear();
    m_linkingCsrf.clear();
    m_linkingHidden = {};
}

void KratosRequests::signInWithPassword(const QString &email, const QString &password, Callback done) {
    get(m_http, url(QStringLiteral("self-service/login/api")), [this, email, password, done](const HttpReply &flow) {
        const QString action = actionOf(objectOf(flow));
        if (action.isEmpty()) {
            done(unusable(flow, AccountText::signInFailed()));
            return;
        }
        const QJsonObject body{{QStringLiteral("method"), QStringLiteral("password")},
                               {QStringLiteral("identifier"), email},
                               {QStringLiteral("password"), password}};
        post(m_http, QUrl(action), body, [this, email, done](const HttpReply &reply) {
            const QString token = sessionTokenOf(reply);
            if (!token.isEmpty()) {
                done(AuthResult::success(token));
                return;
            }
            const ParsedError error = parseKratosError(reply, QStringLiteral("Sign-in failed"));
            if (error.kind == FailureKind::EmailVerificationRequired) {
                beginVerification(error.email.isEmpty() ? email : error.email, error.flowId, done);
                return;
            }
            QString message = error.kind == FailureKind::InvalidCredentials
                                  ? AccountText::passwordSignInInvalidCredentials()
                                  : AccountText::userMessage(error.kind);
            if (message.isEmpty())
                message = AccountText::signInFailed();
            done(failureFromReply(reply, message, error.kind));
        });
    });
}

void KratosRequests::signUp(const QString &name, const QString &email, const QString &password, Callback done) {
    get(m_http, url(QStringLiteral("self-service/registration/api")), [this, name, email, password, done](const HttpReply &flow) {
        const QString action = actionOf(objectOf(flow));
        if (action.isEmpty()) {
            done(unusable(flow, AccountText::signUpFailed()));
            return;
        }
        QJsonObject traits{{QStringLiteral("email"), email}};
        if (!name.trimmed().isEmpty())
            traits.insert(QStringLiteral("name"), name);
        const QJsonObject body{{QStringLiteral("method"), QStringLiteral("password")},
                               {QStringLiteral("password"), password},
                               {QStringLiteral("traits"), traits}};
        post(m_http, QUrl(action), body, [this, email, done](const HttpReply &reply) {
            const QString token = sessionTokenOf(reply);
            if (!token.isEmpty()) {
                for (const QJsonValue &entry : objectOf(reply).value(QStringLiteral("continue_with")).toArray()) {
                    const QJsonObject next = entry.toObject();
                    if (next.value(QStringLiteral("action")).toString() != QLatin1String("show_verification_ui"))
                        continue;
                    const QJsonObject verification = next.value(QStringLiteral("flow")).toObject();
                    const QString flowId = verification.value(QStringLiteral("id")).toString();
                    if (!flowId.isEmpty()) {
                        beginVerification(verification.value(QStringLiteral("verifiable_address")).toString(email), flowId, done);
                        return;
                    }
                    break;
                }
                done(AuthResult::success(token));
                return;
            }
            const ParsedError error = parseKratosError(reply, QStringLiteral("Registration failed"));
            if (error.kind == FailureKind::EmailVerificationRequired) {
                beginVerification(error.email.isEmpty() ? email : error.email, error.flowId, done);
                return;
            }
            if (error.kind == FailureKind::SettingsConflict) {
                done(AuthResult::failure(AccountText::existingAccount(), Outcome::ExistingAccount));
                return;
            }
            QString message = error.kind == FailureKind::InvalidCredentials ? QString() : AccountText::userMessage(error.kind);
            if (message.isEmpty())
                message = AccountText::signUpFailed();
            done(failureFromReply(reply, message, error.kind));
        });
    });
}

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

void KratosRequests::fetchVerificationIfSent(const QString &flowId, std::function<void(bool sent, bool reached)> done) {
    get(m_http, url(QStringLiteral("self-service/verification/flows?id="), flowId), [this, done](const HttpReply &reply) {
        const QJsonObject object = objectOf(reply);
        const QString state = object.value(QStringLiteral("state")).toString();
        const QString action = actionOf(object);
        const bool sent = !state.isEmpty() && state != QLatin1String("choose_method") && !action.isEmpty()
                          && expiryOf(object) > QDateTime::currentDateTimeUtc();
        if (sent)
            m_verificationUrl = action;
        done(sent, reply.hasResponse());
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
    fetchVerificationIfSent(flowId, [this, email, known, shown, done](bool sent, bool reached) {
        if (sent) {
            done(shown);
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

} // namespace Kivi::Account
