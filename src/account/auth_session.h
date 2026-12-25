#pragma once

#include "account/identity_http.h"
#include "account/session.h"
#include "account/session_store.h"
#include "account/sign_in.h"
#include "core/endpoints.h"
#include "core/timings.h"

#include <memory>
#include <optional>

namespace kivi::account {

// Sign-in and sign-out. At most one sign-in attempt and one session exist, and
// starting an attempt ends the one before it.
//
// Every Reply is called once, from the event loop, with an empty result. A
// false `ok` with an empty error means the attempt was cancelled, replaced or
// declined: there is nothing to show.
class AuthSession : public QObject {
    Q_OBJECT

public:
    AuthSession(const Kivi::Endpoints &endpoints, const QString &sessionFile,
                const Kivi::Timings &timings = Kivi::kTimings, QObject *parent = nullptr);
    ~AuthSession() override;

    void requestEmailCode(const QString &email, Reply reply);
    void submitEmailCode(const QString &code, Reply reply);
    void signInWithPassword(const QString &email, const QString &password, Reply reply);
    void signInWithGoogle(Reply reply);
    void cancelSignIn();
    void signOut();

    // Another way of signing in: build a SignInAttempt on signInContext().
    SignInContext signInContext();
    void attempt(std::unique_ptr<SignInAttempt> next, Reply reply);

    bool signedIn() const { return m_session != nullptr; }
    std::optional<AccountScope> scope() const;
    void bearer(QObject *context, BearerCallback callback);
    void refreshBearer(QObject *context, BearerCallback callback);
    SignInState state() const;
    // Signed out with nothing left in the keyring or on disk.
    bool secretsCleared() const;

signals:
    // Signed in, signed out, or moved to another organisation or workspace.
    void scopeChanged();
    void stateChanged();

private:
    void endAttempt();
    void attemptDone(const SignInResult &result);
    void adopt(const Credentials &credentials);

    Kivi::Endpoints m_endpoints;
    Kivi::Timings m_timings;
    IdentityHttp m_http;
    SessionStore m_store;
    std::unique_ptr<Session> m_session;
    std::unique_ptr<SignInAttempt> m_attempt;
    Reply m_reply;
    std::optional<CodeFlow> m_codeFlow;
    QString m_pendingEmail;
    bool m_otpSent = false;
};

} // namespace kivi::account
