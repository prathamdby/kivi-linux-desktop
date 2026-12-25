#pragma once

#include "ui/models/accountpage.h"

#include <QVariantList>

namespace kivi::ui {

class ShortcutsModel : public AccountPage {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY changed)
    Q_PROPERTY(int activeLimit READ activeLimit NOTIFY changed)

public:
    explicit ShortcutsModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList items() const { return m_items; }
    int activeCount() const { return m_activeCount; }
    int activeLimit() const { return m_activeLimit; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE int createShortcut(const QString &trigger, const QString &replacement,
                                   const QString &description);
    Q_INVOKABLE int updateShortcut(const QString &itemId, const QString &trigger,
                                   const QString &replacement, const QString &description);
    Q_INVOKABLE void deleteShortcut(const QString &itemId);

signals:
    void requestFinished(int requestId, bool ok);

protected:
    void clearAccountData() override;

private:
    void applyEvent(const QJsonObject &payload);
    int mutation(const QString &command, const QJsonObject &params);

    QVariantList m_items;
    int m_activeCount = 0;
    int m_activeLimit = 0;
    int m_nextTicket = 0;
};

} // namespace kivi::ui
