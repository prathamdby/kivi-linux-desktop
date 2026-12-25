#include "account/sign_in.h"

#include "account/token_mint.h"

#include <QJsonDocument>
#include <QTimer>

namespace kivi::account {

namespace {

QString actionOf(const QJsonObject &flow) {
    return flow.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
}

} // namespace

void SignInAttempt::run(Done done) {
    m_done = std::move(done);
    start();
}

void SignInAttempt::finish(const SignInResult &result) {
    QTimer::singleShot(0, this, [this, result] {
        if (auto done = std::exchange(m_done, {}))
            done(result);
    });
}

void SignInAttempt::get(const QString &url, IdentityHttp::Callback callback, int timeoutMs,
                        const IdentityHttp::Headers &headers) {
    m_context.http.send("GET", url, {}, headers, timeoutMs > 0 ? timeoutMs : m_context.timings.account.request,
                        this, std::move(callback));
}

void SignInAttempt::post(const QString &url, const QJsonObject &body, IdentityHttp::Callback callback) {
    m_context.http.send("POST", url, QJsonDocument(body).toJson(QJsonDocument::Compact), {},
                        m_context.timings.account.request, this, std::move(callback));
}

void SignInAttempt::openLoginFlow(const QString &url,
                                  std::function<void(const IdentityResponse &, const LoginFlow &)> then) {
    get(url, [then = std::move(then)](const IdentityResponse &response) {
        then(response,
             {actionOf(response.json),
              response.json.value(QStringLiteral("session_token_exchange_code")).toString(),
              identityTime(response.json.value(QStringLiteral("issued_at")).toString())});
    });
}

void SignInAttempt::signInFrom(const IdentityResponse &response, const QString &typedEmail) {
    if (!response.ok) {
        fail(response.error);
        return;
    }
    const QString token = response.json.value(QStringLiteral("session_token")).toString();
    if (token.isEmpty()) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Sarvam did not return a session token."), {}, {}});
        return;
    }
    signInWith(token, typedEmail);
}

void SignInAttempt::signInWith(const QString &sessionToken, const QString &typedEmail) {
    get(
        m_context.endpoints.kratos + QStringLiteral("sessions/whoami"),
        [this, sessionToken, typedEmail](const IdentityResponse &response) {
            if (!response.ok) {
                fail(response.error);
                return;
            }
            const QJsonObject identity = response.json.value(QStringLiteral("identity")).toObject();
            const QJsonObject traits = identity.value(QStringLiteral("traits")).toObject();
            Credentials who;
            who.sessionToken = sessionToken;
            who.userId = identity.value(QStringLiteral("id")).toString();
            who.name = traits.value(QStringLiteral("name")).toString();
            who.email = traits.value(QStringLiteral("email")).toString();
            if (who.email.isEmpty())
                who.email = typedEmail;
            mintToken(m_context.http, m_context.endpoints, m_context.timings, sessionToken, {}, this,
                      [this, who](const MintedToken &minted) mutable {
                          if (!minted.ok) {
                              fail(minted.error);
                              return;
                          }
                          who.setToken(minted.token, minted.expires);
                          finish({true, {}, who, {}});
                      });
        },
        0, {{"X-Session-Token", sessionToken.toUtf8()}});
}

PasswordSignIn::PasswordSignIn(const SignInContext &context, const QString &email, const QString &password)
    : SignInAttempt(context), m_email(email.trimmed()), m_password(password) {}

void PasswordSignIn::start() {
    if (m_email.isEmpty() || m_password.isEmpty()) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Enter your email and password."), {}, {}});
        return;
    }
    openLoginFlow(context().endpoints.kratos + QStringLiteral("self-service/login/api"),
                  [this](const IdentityResponse &response, const LoginFlow &flow) {
                      if (!response.ok || flow.actionUrl.isEmpty()) {
                          fail(response.ok ? Message{QT_TRANSLATE_NOOP("Kivi", "Could not start sign-in with Sarvam."), {}, {}}
                                           : response.error);
                          return;
                      }
                      post(flow.actionUrl,
                           {{QStringLiteral("method"), QStringLiteral("password")},
                            {QStringLiteral("identifier"), m_email},
                            {QStringLiteral("password"), m_password}},
                           [this](const IdentityResponse &submitted) { signInFrom(submitted, m_email); });
                  });
}

EmailCodeRequest::EmailCodeRequest(const SignInContext &context, const QString &email)
    : SignInAttempt(context), m_email(email.trimmed()) {}

void EmailCodeRequest::start() {
    if (!m_email.contains(QLatin1Char('@'))) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Enter your email address first."), {}, {}});
        return;
    }
    openLoginFlow(context().endpoints.kratos + QStringLiteral("self-service/login/api"),
                  [this](const IdentityResponse &response, const LoginFlow &flow) {
                      if (!response.ok || flow.actionUrl.isEmpty()) {
                          fail(response.ok ? Message{QT_TRANSLATE_NOOP("Kivi", "Could not start sign-in with Sarvam."), {}, {}}
                                           : response.error);
                          return;
                      }
                      post(flow.actionUrl,
                           {{QStringLiteral("method"), QStringLiteral("code")},
                            {QStringLiteral("identifier"), m_email}},
                           [this, action = flow.actionUrl](const IdentityResponse &sent) {
                               if (!sent.ok) {
                                   fail(sent.error);
                                   return;
                               }
                               const QString next = actionOf(sent.json);
                               finish({true, {}, {}, CodeFlow{next.isEmpty() ? action : next, m_email}});
                           });
                  });
}

EmailCodeSignIn::EmailCodeSignIn(const SignInContext &context, const std::optional<CodeFlow> &flow,
                                 const QString &code)
    : SignInAttempt(context), m_flow(flow), m_code(code.trimmed()) {}

void EmailCodeSignIn::start() {
    if (!m_flow) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Request a code first."), {}, {}});
        return;
    }
    if (m_code.isEmpty()) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Enter the code from your email."), {}, {}});
        return;
    }
    post(m_flow->actionUrl,
         {{QStringLiteral("method"), QStringLiteral("code")},
          {QStringLiteral("identifier"), m_flow->email},
          {QStringLiteral("code"), m_code}},
         [this](const IdentityResponse &response) { signInFrom(response, m_flow->email); });
}

} // namespace kivi::account
