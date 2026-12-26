#pragma once

#include "account/identity_http.h"
#include "account/session.h"
#include "account/session_store.h"
#include "account/sign_in.h"
#include "core/endpoints.h"
#include "core/timings.h"
#include "store/keyring_watch.h"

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
    // `removed` hears, once it has been tried, whether nothing is left of the
    // stored sign-in, unless `context` is gone.
    void signOut(QObject *context = nullptr, std::function<void(bool)> removed = {});

    // Another way of signing in: build a SignInAttempt on signInContext().
    SignInContext signInContext();
    void attempt(std::unique_ptr<SignInAttempt> next, Reply reply);

    bool signedIn() const { return m_session != nullptr; }
    std::optional<AccountScope> scope() const;
    void bearer(QObject *context, BearerCallback callback);
    void refreshBearer(QObject *context, BearerCallback callback);
    SignInState state() const;

signals:
    // Signed in, signed out, or moved to another organisation or workspace.
    void scopeChanged();
    void stateChanged();

private:
    // Signs in with what was saved, or waits for the keyring that would not say.
    void restore();
    void endAttempt();
    void attemptDone(const SignInResult &result);
    // Ends the attempt: its answer, and the session it brought if there is one.
    void conclude(bool ok, const Message &error, const std::optional<Credentials> &arrived);
    void adopt(const Credentials &credentials);

    Kivi::Endpoints m_endpoints;
    Kivi::Timings m_timings;
    IdentityHttp m_http;
    SessionStore m_store;
    // Waiting while a saved sign-in may be out of reach. A sign-in that succeeds
    // or a sign-out ends it.
    kivi::store::KeyringWatch m_watch;
    std::unique_ptr<Session> m_session;
    std::unique_ptr<SignInAttempt> m_attempt;
    Reply m_reply;
    // The attempt's sign-in is being written and is not yet the session.
    bool m_keeping = false;
    std::optional<CodeFlow> m_codeFlow;
    QString m_pendingEmail;
    bool m_otpSent = false;
};

} // namespace kivi::account
