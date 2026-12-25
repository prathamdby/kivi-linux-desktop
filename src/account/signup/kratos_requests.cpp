#include "account/signup/kratos_detail.h"

namespace kivi::account {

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

} // namespace kivi::account
