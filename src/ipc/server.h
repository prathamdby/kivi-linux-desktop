#pragma once

#include "core/ports.h"
#include "ipc/protocol.h"

#include <QHash>
#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <memory>

namespace kivi::ipc {

enum class Access { Control, App }; // Control commands need no handshake

class Server : public QObject, public Commands {
    Q_OBJECT

public:
    explicit Server(QObject *parent = nullptr);
    ~Server() override;

    // False when another service owns the socket.
    bool listen(const QString &socketPath);
    // Drops every client, command and topic.
    void close();
    void on(const QString &command, Access, Handler);

    void command(const QString &name, Handler handler) override { on(name, Access::App, std::move(handler)); }
    void topic(const QString &name, std::function<QJsonObject()> snapshot) override;
    void publish(const QString &topic) override;
    // To windows and pills only.
    void publish(const QString &topic, const QJsonObject &payload);
    // What the registered `status` command replies with.
    QJsonObject status() const override;

signals:
    void shutdownRequested();

private:
    struct Connection {
        QByteArray buffer;
        bool greeted = false; // sent `hello`, so it gets events
        bool current = false; // and speaks this protocol
    };
    struct Command {
        Access access = Access::App;
        Handler handler;
    };

    void accept();
    void read(QLocalSocket *socket);
    void handle(QLocalSocket *socket, const QJsonObject &request);
    void greet(QLocalSocket *socket, const QJsonObject &request);

    std::unique_ptr<QLockFile> m_lock;
    QLocalServer m_server;
    QString m_path;
    QHash<QLocalSocket *, Connection> m_connections;
    QHash<QString, Command> m_commands;
    QList<QPair<QString, std::function<QJsonObject()>>> m_topics;
};

} // namespace kivi::ipc
