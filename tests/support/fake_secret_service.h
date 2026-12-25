#pragma once

// Stands in for the secret service on the session bus, for what Kivi asks of it
// directly. secret-tool itself is the one in fake_keyring.h.

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>

namespace support {

class FakeSecretService : public QDBusVirtualObject {
public:
    // The default collection.
    bool locked = true;
    // The item asked for is only in another collection, which is locked.
    bool itemLockedElsewhere = false;
    // How many times it was asked which collection is the default.
    int asked = 0;

    // False without a session bus, or with a secret service already on it.
    bool join() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        return bus.isConnected() && bus.registerService(QStringLiteral("org.freedesktop.secrets"))
               && bus.registerVirtualObject(QStringLiteral("/org/freedesktop/secrets"), this,
                                            QDBusConnection::SubPath);
    }

    ~FakeSecretService() override {
        QDBusConnection::sessionBus().unregisterService(QStringLiteral("org.freedesktop.secrets"));
    }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        const auto answer = [&](const QVariantList &arguments) {
            return connection.send(message.createReply(arguments));
        };
        if (message.member() == QLatin1String("ReadAlias")) {
            ++asked;
            return answer({QVariant::fromValue(
                QDBusObjectPath(QStringLiteral("/org/freedesktop/secrets/collection/login")))});
        }
        if (message.member() == QLatin1String("Get"))
            return answer({QVariant::fromValue(QDBusVariant(locked))});
        if (message.member() == QLatin1String("SearchItems")) {
            QList<QDBusObjectPath> elsewhere;
            if (itemLockedElsewhere)
                elsewhere << QDBusObjectPath(QStringLiteral("/org/freedesktop/secrets/collection/other/1"));
            return answer({QVariant::fromValue(QList<QDBusObjectPath>()), QVariant::fromValue(elsewhere)});
        }
        return false;
    }
};

} // namespace support
