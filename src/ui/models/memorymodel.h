#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

class MemoryModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QVariantList tombstones READ tombstones NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit MemoryModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList items() const { return m_items; }
    QVariantList tombstones() const { return m_tombstones; }
    bool loading() const { return m_loading; }
    bool loaded() const { return m_loaded; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void forget(const QString &itemId);
    Q_INVOKABLE void setLearning(const QString &itemId, bool enabled);
    Q_INVOKABLE void restore(const QString &itemId);

signals:
    void changed();

private:
    void applyEvent(const QJsonObject &payload);
    bool prepareMutation();
    void mutation(const QString &command, const QJsonObject &params);

    QVariantList m_items;
    QVariantList m_tombstones;
    bool m_loading = false;
    bool m_loaded = false;
    QString m_error;
};

} // namespace kivi::ui
