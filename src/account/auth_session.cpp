#include "account/auth_session.h"

#include "account/google_sign_in.h"

#include <QJsonDocument>
#include <QTimer>

namespace kivi::account {

AuthSession::AuthSession(const Kivi::Endpoints &endpoints, const QString &sessionFile, const Kivi::Timings &timings,
                         QObject *parent)
    : QObject(parent), m_endpoints(endpoints), m_timings(timings), m_store(sessionFile),
      m_watch(m_store.keyringKey(), timings) {
    connect(&m_watch, &kivi::store::KeyringWatch::opened, this, &AuthSession::restore);
    restore();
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

void AuthSession::restore() {
    // Not over a sign-in that is still being made or written.
    if (m_attempt || m_store.writing()) {
        m_watch.start();
        return;
    }
    const SavedSignIn saved = m_store.load();
    if (saved.askLater)
        m_watch.start();
    if (!saved.credentials)
        return;
    adopt(*saved.credentials);
    emit scopeChanged();
    emit stateChanged();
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
    // The store was already asked for the sign-in that is now dropped. Removed
    // first, so it is not loaded later even if the old one cannot be put back.
    if (std::exchange(m_keeping, false)) {
        m_store.clear();
        if (m_session)
            m_store.save(m_session->credentials());
    }
    if (Reply reply = std::exchange(m_reply, {}))
        QTimer::singleShot(0, this, [reply] { reply(false, {}, {}); });
    m_watch.checkNow();
}

void AuthSession::cancelSignIn() {
    endAttempt();
    emit stateChanged();
}

void AuthSession::attemptDone(const SignInResult &result) {
    if (result.codeFlow) {
        m_codeFlow = result.codeFlow;
        m_otpSent = true;
    }
    if (!result.credentials) {
        conclude(result.ok, result.error, std::nullopt);
        return;
    }
    // Nobody is signed in until the sign-in has been written.
    m_keeping = true;
    m_store.save(*result.credentials, m_attempt.get(), [this, credentials = *result.credentials](bool kept) {
        m_keeping = false;
        if (kept)
            conclude(true, {}, credentials);
        else
            conclude(false, {QT_TRANSLATE_NOOP("Kivi", "Could not save your sign-in.")}, std::nullopt);
    });
}

void AuthSession::conclude(bool ok, const Message &error, const std::optional<Credentials> &arrived) {
    const Reply reply = std::exchange(m_reply, {});
    // The attempt may be the caller.
    m_attempt.release()->deleteLater();
    if (arrived) {
        adopt(*arrived);
        emit scopeChanged();
    } else {
        m_watch.checkNow();
    }
    if (reply)
        reply(ok, {}, error);
    emit stateChanged();
}

void AuthSession::adopt(const Credentials &credentials) {
    m_watch.stop();
    m_codeFlow.reset();
    m_pendingEmail.clear();
    m_otpSent = false;
    m_session = std::make_unique<Session>(credentials, m_http, m_endpoints, m_timings, m_store);
    connect(m_session.get(), &Session::tenantChanged, this, &AuthSession::scopeChanged);
}

void AuthSession::signOut(QObject *context, std::function<void(bool)> removed) {
    m_watch.stop();
    endAttempt();
    const QString token = m_session ? m_session->credentials().sessionToken : QString();
    m_session.reset();
    m_codeFlow.reset();
    m_pendingEmail.clear();
    m_otpSent = false;
    emit scopeChanged();
    emit stateChanged();
    // After the signals: what hears the answer must find the account left.
    m_store.clear(context, std::move(removed));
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

} // namespace kivi::account
