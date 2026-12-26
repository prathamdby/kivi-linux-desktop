#include "ui/models/accountmodel.h"

#include <QJsonObject>

namespace kivi::ui {

AccountModel::AccountModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("state"))
            applyState(stateFrom(payload));
    });
}

void AccountModel::signInWithGoogle() {
    command(QStringLiteral("google_signin"));
}

void AccountModel::cancelGoogleSignIn() {
    command(QStringLiteral("google_cancel"));
}

void AccountModel::requestOtp(const QString &email) {
    command(QStringLiteral("otp_request"), {{QStringLiteral("email"), email}});
}

void AccountModel::submitOtp(const QString &code) {
    command(QStringLiteral("otp_verify"), {{QStringLiteral("code"), code}});
}

void AccountModel::signInWithPassword(const QString &email, const QString &password) {
    command(QStringLiteral("login_password"),
            {{QStringLiteral("email"), email}, {QStringLiteral("password"), password}});
}

void AccountModel::signOut() {
    command(QStringLiteral("sign_out"));
}

void AccountModel::command(const QString &name, const QJsonObject &params) {
    request(name, params, [this](bool ok, const QJsonObject &result, const Message &error) {
        if (!ok) {
            reportNotice(error.raw);
            return;
        }
        if (result.contains(QStringLiteral("signedIn")))
            applyState(result);
    });
}

void AccountModel::applyState(const QJsonObject &state) {
    noteSignedIn(state.value(QStringLiteral("signedIn")).toBool());
    m_email = state.value(QStringLiteral("email")).toString();
    m_name = state.value(QStringLiteral("name")).toString();
    m_pendingEmail = state.value(QStringLiteral("pendingEmail")).toString();
    m_otpSent = state.value(QStringLiteral("otpSent")).toBool();
    m_busy = state.value(QStringLiteral("busy")).toBool();
    m_oauthPending = state.value(QStringLiteral("oauthPending")).toBool();
    emit changed();
}

} // namespace kivi::ui
