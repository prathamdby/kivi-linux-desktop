#include "ui/models/memorymodel.h"

#include "ui/models/memoryrows.h"

#include <QJsonObject>

namespace kivi::ui {

MemoryModel::MemoryModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, tr("Sign in to manage memory."), true, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("memory"))
            applyEvent(unwrapEvent(payload));
    });
}

void MemoryModel::clearAccountData() {}

void MemoryModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject forest = payload.value(QStringLiteral("forest")).toObject();
    m_items = memoryRows(forest);
    m_tombstones = tombstoneRows(forest);
    setLoading(payload.value(QStringLiteral("loading")).toBool(false));
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    setError(errorText(payload));
    emit changed();
}

void MemoryModel::refresh() {
    setError(QString());
    if (!signedIn()) {
        m_items.clear();
        m_tombstones.clear();
        setLoading(false);
        m_loaded = false;
        emit changed();
        return;
    }
    QString offline;
    if (unavailable(offline)) {
        setError(offline);
        setLoading(false);
        emit changed();
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("memory_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

void MemoryModel::forget(const QString &itemId) {
    if (!beginChange())
        return;
    mutation(QStringLiteral("memory_delete"), {{QStringLiteral("itemId"), itemId}});
}

void MemoryModel::setLearning(const QString &itemId, bool enabled) {
    if (!beginChange())
        return;
    mutation(QStringLiteral("memory_set_learning"),
             {{QStringLiteral("itemId"), itemId}, {QStringLiteral("learningEnabled"), enabled}});
}

void MemoryModel::restore(const QString &itemId) {
    if (!beginChange())
        return;
    mutation(QStringLiteral("memory_restore"), {{QStringLiteral("itemId"), itemId}});
}

void MemoryModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

} // namespace kivi::ui
