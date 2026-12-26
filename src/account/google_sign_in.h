#pragma once

#include "account/loopback_listener.h"
#include "account/sign_in.h"

#include <QTimer>

namespace kivi::account {

// The official Kivi sign-in: Google in the person's browser, by way of Kivi's
// landing page, back to this machine.
class GoogleSignIn : public SignInAttempt {
public:
    explicit GoogleSignIn(const SignInContext &context);

    bool waitsForBrowser() const override { return true; }

private:
    void start() override;
    void openFlow();
    void openBrowser(const LoginFlow &flow);
    void cameBack(const QUrl &url);

    LoopbackListener m_listener;
    QTimer m_patience;
    QString m_initCode;
    QDateTime m_issuedAt;
    bool m_cameBack = false;
};

} // namespace kivi::account
