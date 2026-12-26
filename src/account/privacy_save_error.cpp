#include "account/privacy_save_error.h"

#include <QJsonDocument>
#include <QNetworkInformation>

namespace kivi::account {

Message privacySaveError(int status, const QJsonObject &body, bool offline) {
    if (offline)
        return {QT_TRANSLATE_NOOP("Kivi", "We couldn't save this. You're offline. Connect to the internet and try again.")};
    if (status == 0)
        return {QT_TRANSLATE_NOOP("Kivi", "We couldn't save this. We couldn't connect. Check your internet and try again.")};
    if (status == 401)
        return {QT_TRANSLATE_NOOP("Kivi", "You were signed out, so this didn't save. Sign in and try again.")};
    if (status == 403) {
        const QByteArray text = QJsonDocument(body).toJson(QJsonDocument::Compact);
        if (text.contains("org_enforced"))
            return {QT_TRANSLATE_NOOP("Kivi", "Your organization enforces zero data retention. This can't be changed here.")};
        if (text.contains("org_managed"))
            return {QT_TRANSLATE_NOOP("Kivi", "This setting is managed by your organization.")};
        return {QT_TRANSLATE_NOOP("Kivi", "Only an organization owner can change this.")};
    }
    if (status >= 500 && status < 600)
        return {QT_TRANSLATE_NOOP("Kivi", "We couldn't save this. We had a problem on our side. Try again in a moment.")};
    return {QT_TRANSLATE_NOOP("Kivi", "We couldn't save this. Try again.")};
}

bool deviceIsOffline() {
    QNetworkInformation::loadDefaultBackend();
    const QNetworkInformation *network = QNetworkInformation::instance();
    return network && network->reachability() == QNetworkInformation::Reachability::Disconnected;
}

} // namespace kivi::account
