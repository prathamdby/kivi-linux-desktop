#include "account/google_sign_in.h"

#include "account/oauth_urls.h"

#include <QProcess>
#include <QStandardPaths>

namespace kivi::account {

namespace {

bool openInBrowser(const QString &url) {
    const QString opener = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (!opener.isEmpty() && QProcess::startDetached(opener, {url}))
        return true;
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    return !gio.isEmpty() && QProcess::startDetached(gio, {QStringLiteral("open"), url});
}

} // namespace

GoogleSignIn::GoogleSignIn(const SignInContext &context)
    : SignInAttempt(context), m_listener(context.keeper, nullptr) {
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, [this] {
        m_listener.close();
        fail({QT_TRANSLATE_NOOP("Kivi", "Google sign-in didn't finish in your browser. Try again."), {}, {}});
    });
    m_listener.onCallback = [this](const QUrl &url) { cameBack(url); };
}

void GoogleSignIn::start() {
    if (!m_listener.listen(context().endpoints.loopbackPort)) {
        fail({QT_TRANSLATE_NOOP("Kivi", "Could not start Kivi sign-in: port 51234 is already in use. Close any other Kivi window and try again."), {}, {}});
        return;
    }
    m_patience.start(context().timings.account.googleSignIn);
    // The landing page has to be the one that hands back to this machine.
    get(
        context().endpoints.signInLanding,
        [this](const IdentityResponse &probe) {
            if (!probe.ok || !probe.raw.contains(context().endpoints.loopbackCallback().toLatin1())) {
                fail({QT_TRANSLATE_NOOP("Kivi", "Kivi sign-in is unavailable right now. Check your connection and try again."), {}, {}});
                return;
            }
            openFlow();
        },
        context().timings.account.landingProbe);
}

void GoogleSignIn::openFlow() {
    openLoginFlow(loginFlowUrl(context().endpoints, context().endpoints.signInLanding),
                  [this](const IdentityResponse &response, const LoginFlow &flow) {
                      if (!response.ok) {
                          fail(response.error);
                          return;
                      }
                      if (flow.actionUrl.isEmpty() || flow.exchangeCode.isEmpty()) {
                          fail({QT_TRANSLATE_NOOP("Kivi", "Kivi did not return a sign-in flow."), {}, {}});
                          return;
                      }
                      openBrowser(flow);
                  });
}

void GoogleSignIn::openBrowser(const LoginFlow &flow) {
    m_initCode = flow.exchangeCode;
    m_issuedAt = flow.issuedAt;
    post(flow.actionUrl,
         {{QStringLiteral("method"), QStringLiteral("oidc")}, {QStringLiteral("provider"), QStringLiteral("google")}},
         [this](const IdentityResponse &response) {
             // The service answers "go to the browser" with 422.
             if (response.status == 422) {
                 QString redirect = response.json.value(QStringLiteral("redirect_browser_to")).toString();
                 if (redirect.isEmpty()) {
                     fail({QT_TRANSLATE_NOOP("Kivi", "Kivi did not return a Google sign-in link."), {}, {}});
                     return;
                 }
                 redirect += (redirect.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?'))
                             + QStringLiteral("prompt=select_account");
                 if (!openInBrowser(googleStartUrl(context().endpoints, redirect)))
                     fail({QT_TRANSLATE_NOOP("Kivi", "Could not open your browser for Google sign-in."), {}, {}});
                 return;
             }
             // Already signed in: no browser needed.
             if (response.ok) {
                 m_listener.close();
                 m_patience.stop();
             }
             signInFrom(response, {});
         });
}

void GoogleSignIn::cameBack(const QUrl &url) {
    if (std::exchange(m_cameBack, true))
        return;
    m_listener.close();
    const OAuthCallback callback = parseOAuthCallback(url);
    if (!callback.error.isEmpty()) {
        if (callback.error.compare(QStringLiteral("access_denied"), Qt::CaseInsensitive) == 0)
            finish({});
        else
            fail({QT_TRANSLATE_NOOP("Kivi", "Couldn't complete Google sign-in. Try again."), {}, {}});
        return;
    }
    if (callback.code.isEmpty()) {
        fail({QT_TRANSLATE_NOOP("Kivi", "This email already has a Kivi account. Sign in with your email and password below instead."), {}, {}});
        return;
    }
    get(tokenExchangeUrl(context().endpoints, m_initCode, callback.code), [this](const IdentityResponse &response) {
        if (!response.ok) {
            fail({QT_TRANSLATE_NOOP("Kivi", "Could not finish Kivi sign-in: %1"), {response.error.english()}, {}});
            return;
        }
        // A browser already signed in hands back its old session, which may not be the account just picked.
        const QDateTime authenticated = identityTime(response.json.value(QStringLiteral("session")).toObject()
                                                         .value(QStringLiteral("authenticated_at")).toString());
        if (m_issuedAt.isValid() && authenticated.isValid() && authenticated < m_issuedAt.addSecs(-5)
            && !response.json.value(QStringLiteral("session_token")).toString().isEmpty()) {
            fail({QT_TRANSLATE_NOOP("Kivi", "Your browser is already signed in to a Sarvam account, so Kivi couldn't tell which Google account you picked. Sign out at platform.sarvam.ai and try again, or use email and password below."), {}, {}});
            return;
        }
        // The browser is done; what is left has its own time limits.
        m_patience.stop();
        signInFrom(response, {});
    });
}

} // namespace kivi::account
