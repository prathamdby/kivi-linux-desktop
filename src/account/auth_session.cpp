#include "account/auth_session.h"

#include "account/google_sign_in.h"

#include <QJsonDocument>
#include <QTimer>

namespace kivi::account {

AuthSession::AuthSession(const Kivi::Endpoints &endpoints, const QString &sessionFile, const Kivi::Timings &timings,
                         QObject *parent)
    : QObject(parent), m_endpoints(endpoints), m_timings(timings), m_store(sessionFile) {
    if (const std::optional<Credentials> saved = m_store.load())
        adopt(*saved);
}

AuthSession::~AuthSession() = default;

SignInContext AuthSession::signInContext() {
    return {m_http, m_endpoints, m_timings, this};
}

void AuthSession::requestEmailCode(const QString &email, Reply reply) {
    endAttempt();
    m_pendingEmail = email.trimmed();
    m_otpSent = false;
    attempt(std::make_unique<EmailCodeRequest>(signInContext(), email), std::move(reply));
}

void AuthSession::submitEmailCode(const QString &code, Reply reply) {
    attempt(std::make_unique<EmailCodeSignIn>(signInContext(), m_codeFlow, code), std::move(reply));
}

void AuthSession::signInWithPassword(const QString &email, const QString &password, Reply reply) {
    endAttempt();
    m_pendingEmail = email.trimmed();
    attempt(std::make_unique<PasswordSignIn>(signInContext(), email, password), std::move(reply));
}

void AuthSession::signInWithGoogle(Reply reply) {
    endAttempt();
    m_pendingEmail.clear();
    m_otpSent = false;
    attempt(std::make_unique<GoogleSignIn>(signInContext()), std::move(reply));
}

void AuthSession::attempt(std::unique_ptr<SignInAttempt> next, Reply reply) {
    endAttempt();
    m_attempt = std::move(next);
    m_reply = std::move(reply);
    m_attempt->run([this](const SignInResult &result) { attemptDone(result); });
    emit stateChanged();
}

void AuthSession::endAttempt() {
    if (!m_attempt)
        return;
    m_attempt.reset();
    if (Reply reply = std::exchange(m_reply, {}))
        QTimer::singleShot(0, this, [reply] { reply(false, {}, {}); });
}

void AuthSession::cancelSignIn() {
    endAttempt();
    emit stateChanged();
}

void AuthSession::attemptDone(const SignInResult &result) {
    const Reply reply = std::exchange(m_reply, {});
    // The attempt is the caller.
    m_attempt.release()->deleteLater();

    bool ok = result.ok;
    Message error = result.error;
    if (result.codeFlow) {
        m_codeFlow = result.codeFlow;
        m_otpSent = true;
    }
    if (result.credentials) {
        // A sign-in that can't be written still holds until Kivi quits.
        if (!m_store.save(*result.credentials)) {
            ok = false;
            error = {QT_TRANSLATE_NOOP("Kivi", "Could not save your sign-in."), {}, {}};
        }
        m_codeFlow.reset();
        m_pendingEmail.clear();
        m_otpSent = false;
        adopt(*result.credentials);
        emit scopeChanged();
    }
    if (reply)
        reply(ok, {}, error);
    emit stateChanged();
}

void AuthSession::adopt(const Credentials &credentials) {
    m_session = std::make_unique<Session>(credentials, m_http, m_endpoints, m_timings, m_store);
    connect(m_session.get(), &Session::tenantChanged, this, &AuthSession::scopeChanged);
}

void AuthSession::signOut() {
    endAttempt();
    const QString token = m_session ? m_session->credentials().sessionToken : QString();
    m_session.reset();
    m_store.clear();
    m_codeFlow.reset();
    m_pendingEmail.clear();
    m_otpSent = false;
    emit scopeChanged();
    emit stateChanged();
    if (token.isEmpty())
        return;
    m_http.send("DELETE", m_endpoints.kratos + QStringLiteral("self-service/logout/api"),
                QJsonDocument(QJsonObject{{QStringLiteral("session_token"), token}}).toJson(QJsonDocument::Compact), {},
                m_timings.account.request, this, [](const IdentityResponse &) {});
}

std::optional<AccountScope> AuthSession::scope() const {
    if (!m_session)
        return std::nullopt;
    const Credentials &now = m_session->credentials();
    return AccountScope{now.userId, now.orgId, now.workspaceId};
}

void AuthSession::bearer(QObject *context, BearerCallback callback) {
    if (m_session)
        m_session->bearer(context, std::move(callback));
    else
        Session::answer(context, std::move(callback), false, {}, QStringLiteral("Not signed in."));
}

void AuthSession::refreshBearer(QObject *context, BearerCallback callback) {
    if (m_session)
        m_session->refresh(context, std::move(callback));
    else
        Session::answer(context, std::move(callback), false, {}, QStringLiteral("Not signed in."));
}

SignInState AuthSession::state() const {
    SignInState state;
    state.signedIn = signedIn();
    if (m_session) {
        state.email = m_session->credentials().email;
        state.name = m_session->credentials().name;
    }
    state.otpSent = m_otpSent;
    state.pendingEmail = m_pendingEmail;
    state.busy = m_attempt != nullptr;
    state.oauthPending = m_attempt && m_attempt->waitsForBrowser();
    return state;
}

bool AuthSession::secretsCleared() const {
    return !m_session && m_store.isEmpty();
}

} // namespace kivi::account
