#include "ui/models/usagemodel.h"

#include <QJsonObject>

namespace kivi::ui {

UsageModel::UsageModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("usage")) {
            applyUsage(unwrapEvent(payload));
            emit changed();
        }
    });
}

void UsageModel::signedOut() {
    Model::signedOut();
    m_planUsage.clear();
    emit changed();
}

void UsageModel::refresh() {
    QString offline;
    if (unavailable(offline)) {
        m_planUsage.insert(QStringLiteral("loading"), false);
        if (offline.isEmpty())
            m_planUsage.remove(QStringLiteral("error"));
        else
            m_planUsage.insert(QStringLiteral("error"), offline);
        emit changed();
        return;
    }
    if (!signedIn()) {
        m_planUsage.clear();
        emit changed();
        return;
    }
    m_planUsage.insert(QStringLiteral("loading"), true);
    m_planUsage.remove(QStringLiteral("error"));
    emit changed();
    request(QStringLiteral("usage_get"), {{QStringLiteral("retry"), false}},
            [this](bool ok, const QJsonObject &result, const Message &error) {
                if (!ok) {
                    m_planUsage.insert(QStringLiteral("loading"), false);
                    m_planUsage.insert(QStringLiteral("error"), error.raw);
                    emit changed();
                    return;
                }
                if (result.contains(QStringLiteral("loaded"))) {
                    applyUsage(result);
                    emit changed();
                }
            });
}

void UsageModel::applyUsage(const QJsonObject &payload) {
    m_planUsage = payload.toVariantMap();
    m_planUsage.remove(QStringLiteral("event"));
}

} // namespace kivi::ui
