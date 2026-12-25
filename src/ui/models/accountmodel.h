#pragma once

#include "ui/models/model.h"

namespace kivi::ui {

class AccountModel : public Model {
    Q_OBJECT
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString pendingEmail READ pendingEmail NOTIFY changed)
    Q_PROPERTY(bool otpSent READ otpSent NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool oauthPending READ oauthPending NOTIFY changed)

public:
    explicit AccountModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    bool signedIn() const { return m_signedIn; }
    QString email() const { return m_email; }
    QString name() const { return m_name; }
    QString pendingEmail() const { return m_pendingEmail; }
    bool otpSent() const { return m_otpSent; }
    bool busy() const { return m_busy; }
    bool oauthPending() const { return m_oauthPending; }

    Q_INVOKABLE void signInWithGoogle();
    Q_INVOKABLE void cancelGoogleSignIn();
    Q_INVOKABLE void requestOtp(const QString &email);
    Q_INVOKABLE void submitOtp(const QString &code);
    Q_INVOKABLE void signInWithPassword(const QString &email, const QString &password);
    Q_INVOKABLE void signOut();

signals:
    void changed();

private:
    void applyState(const QJsonObject &state);
    void command(const QString &name, const QJsonObject &params = {});

    bool m_signedIn = false;
    QString m_email;
    QString m_name;
    QString m_pendingEmail;
    bool m_otpSent = false;
    bool m_busy = false;
    bool m_oauthPending = false;
};

} // namespace kivi::ui
