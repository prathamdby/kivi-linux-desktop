#include "ui/models/model.h"

#include <QCoreApplication>
#include <QJsonArray>

namespace kivi::ui {

QString errorText(const QJsonObject &object, const QString &errorKey) {
    const QString source = object.value(QStringLiteral("errorSource")).toString();
    if (source.isEmpty())
        return object.value(errorKey).toString();
    QString text = QCoreApplication::translate("Kivi", source.toUtf8().constData());
    const QJsonArray args = object.value(QStringLiteral("errorArgs")).toArray();
    for (int index = args.size(); index >= 1; --index) {
        const QJsonValue value = args.at(index - 1);
        const QString arg = value.isString() ? value.toString()
                            : value.isDouble() ? QString::number(value.toDouble())
                                               : value.toString();
        text.replace(QStringLiteral("%%1").arg(index), arg);
    }
    return text;
}

Model::Model(ServiceClient *client, QObject *parent) : QObject(parent), m_client(client) {
    connect(client, &ServiceClient::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("state"))
            m_signedIn = stateFrom(payload).value(QStringLiteral("signedIn")).toBool(m_signedIn);
    });
}

void Model::request(const QString &command, const QJsonObject &params, ServiceClient::Reply reply) {
    if (m_client->outdated())
        return;
    m_client->request(command, params, this, std::move(reply));
}

void Model::reportNotice(const QString &text) {
    if (!text.isEmpty())
        emit notice(text);
}

QJsonObject Model::unwrapEvent(const QJsonObject &payload) const {
    QJsonObject object = payload;
    object.remove(QStringLiteral("event"));
    return object;
}

QJsonObject Model::stateFrom(const QJsonObject &payload) const {
    const QJsonObject object = unwrapEvent(payload);
    const QJsonValue nested = object.value(QStringLiteral("state"));
    return nested.isObject() ? nested.toObject() : object;
}

} // namespace kivi::ui
