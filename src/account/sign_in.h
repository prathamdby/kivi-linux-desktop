#pragma once

#include "account/credentials.h"
#include "account/identity_http.h"
#include "core/endpoints.h"
#include "core/timings.h"

#include <optional>

namespace kivi::account {

// An emailed code waiting to be typed in.
struct CodeFlow {
    QString actionUrl;
    QString email;
};

struct SignInResult {
    bool ok = false;
    // Why it failed. Empty when it succeeded or the person declined.
    Message error;
    std::optional<Credentials> credentials;
    std::optional<CodeFlow> codeFlow;
};

struct SignInContext {
    IdentityHttp &http;
    Kivi::Endpoints endpoints;
    Kivi::Timings timings;
    // Outlives every attempt.
    QObject *keeper;
};

// One try at signing in, or one step of it. What it asks the network belongs
// to it, so destroying it ends it and nothing that arrives later is seen. A new
// way of signing in is a new subclass, handed to AuthSession::attempt().
class SignInAttempt : public QObject {
public:
    using Done = std::function<void(const SignInResult &)>;

    explicit SignInAttempt(const SignInContext &context) : m_context(context) {}

    // `done` is called once, from the event loop, unless this is destroyed first.
    void run(Done done);
    virtual bool waitsForBrowser() const { return false; }

protected:
    struct LoginFlow {
        QString actionUrl;
        QString exchangeCode;
        QDateTime issuedAt;
    };

    virtual void start() = 0;

    const SignInContext &context() const { return m_context; }
    void get(const QString &url, IdentityHttp::Callback callback, int timeoutMs = 0,
             const IdentityHttp::Headers &headers = {});
    void post(const QString &url, const QJsonObject &body, IdentityHttp::Callback callback);
    // The response carries the failure when the request failed.
    void openLoginFlow(const QString &url, std::function<void(const IdentityResponse &, const LoginFlow &)> then);
    // Ends a successful sign-in: who the session belongs to, then its first token.
    void signInWith(const QString &sessionToken, const QString &typedEmail);
    // Takes the session token from a sign-in reply.
    void signInFrom(const IdentityResponse &response, const QString &typedEmail);

    void finish(const SignInResult &result);
    void fail(const Message &error) { finish({false, error, {}, {}}); }

private:
    SignInContext m_context;
    Done m_done;
};

class PasswordSignIn : public SignInAttempt {
public:
    PasswordSignIn(const SignInContext &context, const QString &email, const QString &password);

private:
    void start() override;

    QString m_email;
    QString m_password;
};

// Asks for a code to be sent by email.
class EmailCodeRequest : public SignInAttempt {
public:
    EmailCodeRequest(const SignInContext &context, const QString &email);

private:
    void start() override;

    QString m_email;
};

class EmailCodeSignIn : public SignInAttempt {
public:
    EmailCodeSignIn(const SignInContext &context, const std::optional<CodeFlow> &flow, const QString &code);

private:
    void start() override;

    std::optional<CodeFlow> m_flow;
    QString m_code;
};

} // namespace kivi::account
