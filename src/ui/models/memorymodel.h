#pragma once

#include "ui/models/accountpage.h"

#include <QVariantList>

namespace kivi::ui {

class MemoryModel : public AccountPage {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QVariantList tombstones READ tombstones NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)

public:
    explicit MemoryModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList items() const { return m_items; }
    QVariantList tombstones() const { return m_tombstones; }
    bool loaded() const { return m_loaded; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void forget(const QString &itemId);
    Q_INVOKABLE void setLearning(const QString &itemId, bool enabled);
    Q_INVOKABLE void restore(const QString &itemId);

protected:
    void clearAccountData() override;

private:
    void applyEvent(const QJsonObject &payload);
    void mutation(const QString &command, const QJsonObject &params);

    QVariantList m_items;
    QVariantList m_tombstones;
    bool m_loaded = false;
};

} // namespace kivi::ui
