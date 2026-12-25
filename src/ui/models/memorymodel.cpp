#include "ui/models/memorymodel.h"

#include "ui/models/memoryrows.h"

#include <QJsonObject>

namespace kivi::ui {

MemoryModel::MemoryModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("memory"))
            applyEvent(unwrapEvent(payload));
    });
}

void MemoryModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject forest = payload.value(QStringLiteral("forest")).toObject();
    m_items = memoryRows(forest);
    m_tombstones = tombstoneRows(forest);
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    m_error = errorText(payload);
    emit changed();
}

void MemoryModel::refresh() {
    m_error.clear();
    if (!signedIn()) {
        m_items.clear();
        m_tombstones.clear();
        m_loading = false;
        m_loaded = false;
        emit changed();
        return;
    }
    if (!client()->connected()) {
        m_loading = false;
        m_error = tr("Kivi is not running.");
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("memory_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

void MemoryModel::forget(const QString &itemId) {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("memory_delete"), {{QStringLiteral("itemId"), itemId}});
}

void MemoryModel::setLearning(const QString &itemId, bool enabled) {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("memory_set_learning"),
             {{QStringLiteral("itemId"), itemId}, {QStringLiteral("learningEnabled"), enabled}});
}

void MemoryModel::restore(const QString &itemId) {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("memory_restore"), {{QStringLiteral("itemId"), itemId}});
}

bool MemoryModel::prepareMutation() {
    m_error.clear();
    if (!signedIn() || !client()->connected()) {
        m_error = client()->connected() ? tr("Sign in to manage memory.") : tr("Kivi is not running.");
        emit changed();
        return false;
    }
    m_loading = true;
    emit changed();
    return true;
}

void MemoryModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

} // namespace kivi::ui
