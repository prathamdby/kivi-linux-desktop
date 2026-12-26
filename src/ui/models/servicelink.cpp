#include "ui/models/servicelink.h"

#include <QJsonObject>

namespace kivi::ui {

ServiceLink::ServiceLink(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    updateConnection();
    connect(&client, &kivi::ipc::Client::connectedChanged, this, [this] { updateConnection(); });
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("state"))
            applyStateError(stateFrom(payload));
    });
}

bool ServiceLink::connected() const {
    return client()->connected();
}

bool ServiceLink::showing() const {
    return client()->showing();
}

bool ServiceLink::serviceFailed() const {
    return client()->serviceFailed();
}

bool ServiceLink::outdated() const {
    return client()->outdated();
}

void ServiceLink::clearError() {
    request(QStringLiteral("clear_error"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        if (!ok && !error.raw.isEmpty())
            showError(error.raw);
    });
}

void ServiceLink::showError(const QString &text) {
    m_error = text;
    emit changed();
}

void ServiceLink::updateConnection() {
    emit changed();
}

void ServiceLink::applyStateError(const QJsonObject &state) {
    const QString error = errorText(state);
    if (error == m_error)
        return;
    m_error = error;
    emit changed();
}

} // namespace kivi::ui
