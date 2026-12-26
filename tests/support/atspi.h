#pragma once

#include "private_bus.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QMutex>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QWaitCondition>

struct AtspiRef {
    QString service;
    QDBusObjectPath path;
};
Q_DECLARE_METATYPE(AtspiRef)

inline QDBusArgument &operator<<(QDBusArgument &argument, const AtspiRef &ref) {
    argument.beginStructure();
    argument << ref.service << ref.path;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiRef &ref) {
    argument.beginStructure();
    argument >> ref.service >> ref.path;
    argument.endStructure();
    return argument;
}

struct AtspiRefList {
    QList<AtspiRef> refs;
};
Q_DECLARE_METATYPE(AtspiRefList)

inline QDBusArgument &operator<<(QDBusArgument &argument, const AtspiRefList &list) {
    argument.beginArray(QMetaType::fromType<AtspiRef>());
    for (const AtspiRef &ref : list.refs)
        argument << ref;
    argument.endArray();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiRefList &list) {
    argument.beginArray();
    while (!argument.atEnd()) {
        AtspiRef ref;
        argument >> ref;
        list.refs.append(ref);
    }
    argument.endArray();
    return argument;
}

struct AtspiStates {
    QList<uint> values;
};
Q_DECLARE_METATYPE(AtspiStates)

inline QDBusArgument &operator<<(QDBusArgument &argument, const AtspiStates &states) {
    argument.beginArray(QMetaType::fromType<uint>());
    for (uint state : states.values)
        argument << state;
    argument.endArray();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, AtspiStates &states) {
    argument.beginArray();
    while (!argument.atEnd()) {
        uint state = 0;
        argument >> state;
        states.values.append(state);
    }
    argument.endArray();
    return argument;
}

namespace support {

class MockAtspi : public QDBusVirtualObject {
public:
    void setAddress(const QString &value) {
        QMutexLocker locker(&m_mutex);
        m_address = value;
    }
    void setFocusedRole(const QString &role) {
        QMutexLocker locker(&m_mutex);
        m_focusedRole = role;
    }
    void setFocused(bool value) {
        QMutexLocker locker(&m_mutex);
        m_focused = value;
    }

    QString introspect(const QString &) const override { return QString(); }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        QMutexLocker locker(&m_mutex);
        const QString path = message.path();
        if (message.interface() == QLatin1String("org.a11y.Bus")
            && message.member() == QLatin1String("GetAddress")) {
            QDBusMessage reply = message.createReply();
            reply << m_address;
            connection.send(reply);
            return true;
        }
        if (message.interface() == QLatin1String("org.a11y.atspi.Accessible")) {
            if (message.member() == QLatin1String("GetChildren")) {
                QStringList children;
                if (path.endsWith(QStringLiteral("/root")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/app");
                else if (path.endsWith(QStringLiteral("/app")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/window");
                else if (path.endsWith(QStringLiteral("/window")))
                    children << QStringLiteral("/org/a11y/atspi/accessible/field");
                QDBusMessage reply = message.createReply();
                AtspiRefList refs;
                for (const QString &child : children)
                    refs.refs.append(
                        AtspiRef{QStringLiteral("org.a11y.atspi.Registry"), QDBusObjectPath(child)});
                reply << QVariant::fromValue(refs);
                connection.send(reply);
                return true;
            }
            if (message.member() == QLatin1String("GetRoleName")) {
                QString role = QStringLiteral("frame");
                if (path.endsWith(QStringLiteral("/app")))
                    role = QStringLiteral("application");
                else if (path.endsWith(QStringLiteral("/field")))
                    role = m_focusedRole;
                else if (path.endsWith(QStringLiteral("/root")))
                    role = QStringLiteral("desktop frame");
                QDBusMessage reply = message.createReply();
                reply << role;
                connection.send(reply);
                return true;
            }
            if (message.member() == QLatin1String("GetState")) {
                QDBusMessage reply = message.createReply();
                AtspiStates states;
                if (path.endsWith(QStringLiteral("/field")) && m_focused)
                    states.values.append(1u << 12);
                reply << QVariant::fromValue(states);
                connection.send(reply);
                return true;
            }
        }
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")
            && message.member() == QLatin1String("Get")) {
            const QVariantList arguments = message.arguments();
            const QString property = arguments.size() > 1 ? arguments.at(1).toString() : QString();
            QString value;
            if (property == QLatin1String("Name")) {
                if (path.endsWith(QStringLiteral("/app")))
                    value = m_appName;
                else if (path.endsWith(QStringLiteral("/window")))
                    value = m_windowTitle;
                else if (path.endsWith(QStringLiteral("/field")))
                    value = QStringLiteral("Field");
                else
                    value = QStringLiteral("Desktop");
            }
            QDBusMessage reply = message.createReply();
            reply << QVariant::fromValue(QDBusVariant(value));
            connection.send(reply);
            return true;
        }
        return false;
    }

private:
    mutable QMutex m_mutex;
    QString m_address;
    QString m_appName = QStringLiteral("firefox");
    QString m_windowTitle = QStringLiteral("Chat");
    QString m_focusedRole = QStringLiteral("text");
    bool m_focused = true;
};

class MockAtspiThread : public QThread {
public:
    void run() override {
        QDBusConnection bus = QDBusConnection::connectToBus(address, connectionName);
        bool good = bus.isConnected();
        QString failure;
        if (!good) {
            failure = QStringLiteral("could not connect mock bus thread");
        } else if (!bus.registerService(QStringLiteral("org.a11y.Bus"))
                   || !bus.registerService(QStringLiteral("org.a11y.atspi.Registry"))
                   || !bus.registerVirtualObject(QStringLiteral("/"), mock, QDBusConnection::SubPath)) {
            good = false;
            failure = QStringLiteral("could not register mock AT-SPI objects");
        }
        {
            QMutexLocker locker(&mutex);
            ok = good;
            ready = true;
            error = failure;
            changed.wakeAll();
        }
        if (good)
            exec();
        bus.unregisterObject(QStringLiteral("/"));
        QDBusConnection::disconnectFromBus(connectionName);
    }

    QString address;
    QString connectionName;
    MockAtspi *mock = nullptr;
    QMutex mutex;
    QWaitCondition changed;
    bool ready = false;
    bool ok = false;
    QString error;
};

class MockAtspiBus {
public:
    bool start(QString *error = nullptr) {
        m_daemon.start(QStringLiteral("dbus-daemon"),
                       support::privateBusArguments(m_config.path()) << QStringLiteral("--print-address=1"));
        if (!m_daemon.waitForStarted(2000)) {
            if (error)
                *error = QStringLiteral("dbus-daemon did not start");
            return false;
        }
        QElapsedTimer timer;
        timer.start();
        while (!m_daemon.canReadLine() && timer.elapsed() < 2000)
            m_daemon.waitForReadyRead(50);
        if (!m_daemon.canReadLine()) {
            if (error)
                *error = QStringLiteral("dbus-daemon did not print an address");
            return false;
        }
        m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
        if (m_address.isEmpty()) {
            if (error)
                *error = QStringLiteral("dbus-daemon returned an empty address");
            return false;
        }
        qDBusRegisterMetaType<AtspiRef>();
        qDBusRegisterMetaType<AtspiRefList>();
        qDBusRegisterMetaType<AtspiStates>();
        m_connectionName = QStringLiteral("kivi-test-atspi-%1").arg(reinterpret_cast<quintptr>(this));
        mock.setAddress(m_address);
        mock.moveToThread(&m_thread);
        m_thread.address = m_address;
        m_thread.connectionName = m_connectionName;
        m_thread.mock = &mock;
        m_thread.start();
        QMutexLocker locker(&m_thread.mutex);
        while (!m_thread.ready && timer.elapsed() < 3000)
            m_thread.changed.wait(&m_thread.mutex, 50);
        if (!m_thread.ok) {
            const QString failure = m_thread.error;
            locker.unlock();
            if (error)
                *error = failure.isEmpty() ? QStringLiteral("mock AT-SPI bus did not start") : failure;
            return false;
        }
        return true;
    }

    QString address() const { return m_address; }

    ~MockAtspiBus() {
        if (m_thread.isRunning()) {
            m_thread.quit();
            if (!m_thread.wait(2000))
                m_thread.terminate();
        }
        if (m_daemon.state() != QProcess::NotRunning) {
            m_daemon.terminate();
            if (!m_daemon.waitForFinished(500))
                m_daemon.kill();
            m_daemon.waitForFinished(200);
        }
    }

    MockAtspi mock;

private:
    QTemporaryDir m_config;
    QProcess m_daemon;
    QString m_address;
    QString m_connectionName;
    MockAtspiThread m_thread;
};

} // namespace support
