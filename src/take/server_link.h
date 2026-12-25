#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/wire.h"

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

#include <functional>

namespace kivi::take {

// One connection to the dictation service: the handshake, keeping it alive, and
// renewing its token. A reconnect is a new ServerLink.
class ServerLink : public QObject {
    Q_OBJECT

public:
    struct Setup {
        QUrl url;
        QString bearer;
        quint32 generation = 1;
        // Built once the server has named the session.
        std::function<QJsonObject(const QString &sessionId)> context;
        std::function<void(QObject *context, BearerCallback)> refreshBearer;
    };

    ServerLink(Setup setup, const Kivi::Timings &timings, QObject *parent = nullptr);
    ~ServerLink() override;

    void open();
    bool isReady() const { return m_ready; }
    quint32 generation() const { return m_setup.generation; }
    void send(const QJsonObject &message);
    void send(const QByteArray &packet);
    // Closes in the background, so the server still gets the last message.
    void close(const QString &reason);

signals:
    void ready();
    void message(const kivi::take::ServerMessage &message);
    void lost(const QString &code, const Message &why);   // another link may do better
    void failed(const QString &code, const Message &why); // another link would not

private:
    void onText(const QString &text);
    void onAck(const ServerMessage &ack);
    void onReady(const ServerMessage &ready);
    void onSocketError();
    void ping();
    void onPongMissing();
    void renewToken();

    const Setup m_setup;
    const Kivi::Timings &m_timings;
    QWebSocket *m_socket;
    QTimer m_handshakeTimer;
    QTimer m_pingTimer;
    QTimer m_pongTimer;
    QTimer m_renewTimer;
    QTimer m_renewAckTimer;
    std::function<void()> m_handshakeExpired;
    int m_missedPongs = 0;
    bool m_acknowledged = false;
    bool m_ready = false;
};

} // namespace kivi::take
