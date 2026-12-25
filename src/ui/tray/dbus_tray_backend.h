#pragma once

#include "ui/tray/tray_host.h"

#include <QDBusConnection>
#include <QObject>
#include <QString>

class QDBusServiceWatcher;

namespace Kivi::Tray {

class DbusMenu;
class SniItem;

// The Linux tray: a StatusNotifierItem and its menu, registered with
// org.kde.StatusNotifierWatcher. It is available while the watcher has accepted
// the item and reports a host that draws icons.
class DbusTrayBackend : public QObject, public TrayBackend {
    Q_OBJECT
public:
    explicit DbusTrayBackend(const QDBusConnection &connection = QDBusConnection::sessionBus(),
                             QObject *parent = nullptr);
    ~DbusTrayBackend() override;

    void start() override;
    void stop() override;
    void setMenu(const QList<MenuEntry> &entries) override;

    QString serviceName() const { return m_serviceName; }

private slots:
    void queryHost();

private:
    bool publish();
    void registerItem();
    void forgetWatcher();
    void report();

    QDBusConnection m_connection;
    SniItem *m_item = nullptr;
    DbusMenu *m_menu = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;
    QString m_serviceName;
    bool m_registered = false;
    bool m_hostPresent = false;
    bool m_reported = false;
    // Destroyed to drop replies from a watcher that has gone.
    QObject *m_replies = nullptr;
};

} // namespace Kivi::Tray
