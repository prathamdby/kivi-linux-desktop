#include "ui/tray/dbus_tray_backend.h"

#include "ui/tray/dbus_menu.h"
#include "ui/tray/sni_item.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>

#include <atomic>

namespace Kivi::Tray {

namespace {

const QString kWatcher = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString kWatcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString kItemPath = QStringLiteral("/StatusNotifierItem");
const QString kMenuPath = QStringLiteral("/MenuBar");
const QString kHostSignals[] = {QStringLiteral("StatusNotifierHostRegistered"),
                                QStringLiteral("StatusNotifierHostUnregistered")};

template <typename Handler>
void onReply(const QDBusPendingCall &call, QObject *context, Handler handler) {
    auto *watcher = new QDBusPendingCallWatcher(call, context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, handler] {
        watcher->deleteLater();
        handler(watcher->reply());
    });
}

} // namespace

DbusTrayBackend::DbusTrayBackend(const QDBusConnection &connection, QObject *parent)
    : QObject(parent), m_connection(connection), m_menu(new DbusMenu(this)) {
    registerSniTypes();
    registerDbusMenuTypes();
    m_item = new SniItem(kMenuPath, this);
    m_item->activated = [this](const QPoint &pointer) {
        if (activated)
            activated(pointer);
    };
    m_menu->commandChosen = [this](Command command) {
        if (commandChosen)
            commandChosen(command);
    };
}

DbusTrayBackend::~DbusTrayBackend() {
    stop();
}

void DbusTrayBackend::setMenu(const QList<MenuEntry> &entries) {
    m_menu->setEntries(entries);
}

void DbusTrayBackend::start() {
    if (m_watcher || !m_connection.isConnected() || !publish())
        return;
    m_watcher = new QDBusServiceWatcher(kWatcher, m_connection, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                forgetWatcher();
                if (!owner.isEmpty())
                    registerItem();
            });
    for (const QString &signal : kHostSignals)
        m_connection.connect(kWatcher, kWatcherPath, kWatcher, signal, this, SLOT(queryHost()));
    if (m_connection.interface()->isServiceRegistered(kWatcher))
        registerItem();
}

void DbusTrayBackend::stop() {
    if (!m_watcher)
        return;
    delete m_watcher;
    m_watcher = nullptr;
    for (const QString &signal : kHostSignals)
        m_connection.disconnect(kWatcher, kWatcherPath, kWatcher, signal, this, SLOT(queryHost()));
    m_connection.unregisterObject(kItemPath);
    m_connection.unregisterObject(kMenuPath);
    m_connection.unregisterService(m_serviceName);
    m_serviceName.clear();
    forgetWatcher();
}

bool DbusTrayBackend::publish() {
    static std::atomic<int> instances{0};
    const QString name = QStringLiteral("org.kde.StatusNotifierItem-%1-%2")
                             .arg(QCoreApplication::applicationPid())
                             .arg(++instances);
    const auto options = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties
                         | QDBusConnection::ExportAllSignals;
    if (!m_connection.registerObject(kItemPath, m_item, options))
        return false;
    if (!m_connection.registerObject(kMenuPath, m_menu, options) || !m_connection.registerService(name)) {
        m_connection.unregisterObject(kItemPath);
        m_connection.unregisterObject(kMenuPath);
        return false;
    }
    m_serviceName = name;
    return true;
}

void DbusTrayBackend::registerItem() {
    QDBusMessage call =
        QDBusMessage::createMethodCall(kWatcher, kWatcherPath, kWatcher, QStringLiteral("RegisterStatusNotifierItem"));
    call << m_serviceName;
    onReply(m_connection.asyncCall(call), this, [this, generation = m_generation](const QDBusMessage &reply) {
        if (generation != m_generation || reply.type() == QDBusMessage::ErrorMessage)
            return;
        m_registered = true;
        queryHost();
    });
}

void DbusTrayBackend::queryHost() {
    QDBusMessage call = QDBusMessage::createMethodCall(
        kWatcher, kWatcherPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    call << kWatcher << QStringLiteral("IsStatusNotifierHostRegistered");
    onReply(m_connection.asyncCall(call), this, [this, generation = m_generation](const QDBusMessage &reply) {
        if (generation != m_generation)
            return;
        // A watcher that can't say is taken to have a host.
        const QDBusReply<QVariant> value(reply);
        m_hostPresent = !value.isValid() || value.value().toBool();
        report();
    });
}

void DbusTrayBackend::forgetWatcher() {
    ++m_generation;
    m_registered = false;
    m_hostPresent = false;
    report();
}

void DbusTrayBackend::report() {
    const bool available = m_registered && m_hostPresent;
    if (available == m_reported)
        return;
    m_reported = available;
    if (availabilityChanged)
        availabilityChanged(available);
}

} // namespace Kivi::Tray
