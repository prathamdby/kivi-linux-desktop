#include "ipc/server.h"

#include <QCoreApplication>
#include <QFile>
#include <QLocalSocket>
#include <QStringList>
#include <algorithm>

#include "core/timings.h"

using namespace Qt::StringLiterals;

namespace kivi::ipc {
namespace {

void sendReply(QLocalSocket *socket, const QJsonValue &id, bool ok, const QJsonObject &result, const Message &error,
               bool translatable) {
    if (!socket)
        return;
    QJsonObject object{{u"ok"_s, ok}};
    if (!id.isUndefined() && !id.isNull())
        object.insert(u"id"_s, id);
    if (ok)
        object.insert(u"result"_s, result);
    else
        insertError(object, error.isEmpty() ? Message::text(u"Request failed."_s) : error, translatable);
    writeLine(*socket, object);
}

// The order a window receives its first snapshots in.
int snapshotRank(const QString &topic) {
    static const QStringList order{u"state"_s,     u"history"_s, u"shortcuts"_s,
                                   u"clipboard"_s, u"memory"_s,  u"privacy"_s,
                                   u"styles"_s,    u"usage"_s};
    const int rank = order.indexOf(topic);
    return rank < 0 ? order.size() : rank;
}

} // namespace

Server::Server(QObject *parent) : QObject(parent) {
    connect(&m_server, &QLocalServer::newConnection, this, &Server::accept);
}

Server::~Server() { close(); }

void Server::close() {
    for (auto it = m_connections.cbegin(); it != m_connections.cend(); ++it) {
        it.key()->disconnect(this);
        it.key()->abort();
    }
    m_connections.clear();
    m_commands.clear();
    m_topics.clear();
    if (m_server.isListening()) {
        m_server.close();
        QLocalServer::removeServer(m_path);
    }
}

bool Server::listen(const QString &socketPath) {
    m_path = socketPath;
    m_lock = std::make_unique<QLockFile>(socketPath + u".lock"_s);
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock())
        return false;

    // Never steal a socket from a service that is still answering.
    QLocalSocket probe;
    probe.connectToServer(socketPath);
    if (probe.waitForConnected(Kivi::kTimings.ipc.ownerProbe))
        return false;

    QLocalServer::removeServer(socketPath);
    if (!m_server.listen(socketPath))
        return false;
    QFile::setPermissions(socketPath, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

void Server::on(const QString &command, Access access, Handler handler) {
    m_commands.insert(command, Command{access, std::move(handler)});
}

void Server::topic(const QString &name, std::function<QJsonObject()> snapshot) {
    const auto after = std::find_if(m_topics.begin(), m_topics.end(), [&name](const auto &entry) {
        return snapshotRank(entry.first) > snapshotRank(name);
    });
    m_topics.insert(after, {name, std::move(snapshot)});
}

void Server::publish(const QString &topic) {
    for (const auto &entry : std::as_const(m_topics)) {
        if (entry.first == topic)
            publish(topic, entry.second());
    }
}

void Server::publish(const QString &topic, const QJsonObject &payload) {
    QJsonObject event = payload;
    event.insert(u"event"_s, topic);
    const auto sockets = m_connections.keys();
    for (QLocalSocket *socket : sockets) {
        if (m_connections.value(socket).greeted)
            writeLine(*socket, event);
    }
}

QJsonObject Server::status() const {
    QJsonObject status;
    if (const Handler handler = m_commands.value(u"status"_s).handler) {
        handler(QJsonObject(), [&status](bool, const QJsonObject &result, const Message &) { status = result; });
    }
    return status;
}

void Server::accept() {
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        m_connections.insert(socket, Connection{});
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { read(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            m_connections.remove(socket);
            socket->deleteLater();
        });
    }
}

void Server::read(QLocalSocket *socket) {
    Connection &connection = m_connections[socket];
    connection.buffer.append(socket->readAll());
    const QList<QJsonObject> requests = takeLines(connection.buffer);
    const QPointer<QLocalSocket> alive(socket);
    for (const QJsonObject &request : requests) {
        // A failed write drops the client at once, though the socket lives on until
        // the event loop runs; a destroyed server takes the socket with it.
        if (!alive || !m_connections.contains(socket))
            return;
        handle(socket, request);
    }
}

void Server::handle(QLocalSocket *socket, const QJsonObject &request) {
    const QString name = request.value(u"command"_s).toString();
    const QJsonValue id = request.value(u"id"_s);
    const Connection connection = m_connections.value(socket);
    if (name == "hello"_L1) {
        greet(socket, request);
        return;
    }
    if (name == "shutdown"_L1) {
        sendReply(socket, id, true, {}, {}, connection.greeted);
        emit shutdownRequested();
        return;
    }
    const auto command = m_commands.constFind(name);
    if (command == m_commands.constEnd()) {
        sendReply(socket, id, false, {}, Message::text(u"Unknown command: %1"_s.arg(name)), false);
        return;
    }
    if (command->access == Access::App && !connection.current) {
        sendReply(socket, id, false, {}, updatedMessage(), connection.greeted);
        return;
    }
    command->handler(request, [client = QPointer<QLocalSocket>(socket), id, translatable = connection.greeted](
                                  bool ok, const QJsonObject &result, const Message &error) {
        sendReply(client.data(), id, ok, result, error, translatable);
    });
}

void Server::greet(QLocalSocket *socket, const QJsonObject &request) {
    Connection &connection = m_connections[socket];
    connection.greeted = true;
    connection.current = request.value(u"protocol"_s).toInt() == kProtocol;
    sendReply(socket, request.value(u"id"_s), true,
              QJsonObject{{u"protocol"_s, kProtocol},
                          {u"version"_s, QCoreApplication::applicationVersion()}},
              {}, true);
    const auto topics = m_topics;
    for (const auto &entry : topics) {
        QJsonObject event = entry.second();
        event.insert(u"event"_s, entry.first);
        writeLine(*socket, event);
    }
}

} // namespace kivi::ipc
