#pragma once

#include "core/paths.h"
#include "ipc/protocol.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLocalSocket>
#include <QtTest>

namespace support {

// A client that stays connected to the service, the way the window does. It is
// the only place the tests name the protocol's fields.
class Transport {
public:
    bool open() {
        m_socket.connectToServer(KiviPaths::socketPath());
        if (!m_socket.waitForConnected(2000))
            return false;
        send(QStringLiteral("hello"), {{QStringLiteral("protocol"), kivi::ipc::kProtocol},
                                       {QStringLiteral("role"), QStringLiteral("window")}});
        if (!QTest::qWaitFor([this] {
                read();
                return !replies.isEmpty() && events.size() >= 8;
            }, 4000))
            return false;
        return replies.takeFirst().value(QStringLiteral("ok")).toBool();
    }

    // `id` among the arguments names an item, which has a field of its own.
    void send(const QString &command, const QJsonObject &args = {}) {
        QJsonObject request{{QStringLiteral("id"), ++m_id}, {QStringLiteral("command"), command}};
        const bool take = command == QLatin1String("history_delete") || command == QLatin1String("take_retry");
        for (auto it = args.begin(); it != args.end(); ++it) {
            const bool item = it.key() == QLatin1String("id");
            request.insert(item ? (take ? QStringLiteral("takeId") : QStringLiteral("itemId")) : it.key(), it.value());
        }
        sendLine(QJsonDocument(request).toJson(QJsonDocument::Compact));
    }

    void sendLine(const QByteArray &line) {
        m_socket.write(line + '\n');
        m_socket.flush();
    }

    void read() {
        while (m_socket.canReadLine()) {
            const QJsonObject object = QJsonDocument::fromJson(m_socket.readLine()).object();
            if (object.contains(QStringLiteral("event")))
                events.append(object);
            else
                replies.append(object);
        }
    }

    static QString topic(const QJsonObject &event) { return event.value(QStringLiteral("event")).toString(); }

    QList<QJsonObject> events;
    QList<QJsonObject> replies;

private:
    QLocalSocket m_socket;
    int m_id = 0;
};

} // namespace support
