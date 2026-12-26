#include "take/server_link.h"

#include "core/client.h"

#include <QJsonDocument>
#include <QNetworkRequest>
#include <QTimeZone>

using namespace Qt::StringLiterals;

namespace kivi::take {

ServerLink::ServerLink(Setup setup, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_setup(std::move(setup)), m_timings(timings),
      m_socket(new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this)) {
    connect(m_socket, &QWebSocket::connected, this, [this] {
        m_handshakeExpired = [this] {
            emit lost(u"ACK_TIMEOUT"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi did not acknowledge the connection.")});
        };
        m_handshakeTimer.start(m_timings.dictation.ack);
    });
    connect(m_socket, &QWebSocket::textMessageReceived, this, &ServerLink::onText);
    connect(m_socket, &QWebSocket::errorOccurred, this, &ServerLink::onSocketError);
    connect(m_socket, &QWebSocket::disconnected, this, [this] {
        // With no error, as after a clean close, errorString() says "Unknown error".
        const QString why = m_socket->error() == QAbstractSocket::UnknownSocketError ? QString() : m_socket->errorString();
        emit lost(u"CLOSED"_s, why.isEmpty() ? Message{QT_TRANSLATE_NOOP("Kivi", "Kivi closed the connection.")}
                                             : Message::text(why));
    });

    m_handshakeTimer.setSingleShot(true);
    connect(&m_handshakeTimer, &QTimer::timeout, this, [this] { m_handshakeExpired(); });
    m_pingTimer.setInterval(m_timings.dictation.ping);
    connect(&m_pingTimer, &QTimer::timeout, this, &ServerLink::ping);
    m_pongTimer.setSingleShot(true);
    connect(&m_pongTimer, &QTimer::timeout, this, &ServerLink::onPongMissing);
    m_renewTimer.setInterval(m_timings.dictation.authRefresh);
    connect(&m_renewTimer, &QTimer::timeout, this, &ServerLink::renewToken);
    m_renewAckTimer.setSingleShot(true);
    connect(&m_renewAckTimer, &QTimer::timeout, this, [this] {
        emit failed(u"AUTH_REFRESH_TIMEOUT"_s,
                    {QT_TRANSLATE_NOOP("Kivi", "Kivi did not confirm your session refresh. Sign in again.")});
    });
}

ServerLink::~ServerLink() {
    if (m_socket)
        m_socket->disconnect(this);
}

void ServerLink::open() {
    QNetworkRequest request(m_setup.url);
    request.setRawHeader("Authorization", "Bearer " + m_setup.bearer.toUtf8());
    request.setRawHeader("X-Client-Platform", Kivi::kClientPlatform);
    request.setRawHeader("X-Client-Version", Kivi::kClientVersion);
    request.setRawHeader("X-Client-Build", Kivi::kClientBuild);
    request.setRawHeader("X-Client-Timezone", QTimeZone::systemTimeZoneId());
    request.setRawHeader("User-Agent", QByteArray("Kivi/") + Kivi::kClientVersion);
    m_handshakeExpired = [this] {
        emit lost(u"CONNECT_TIMEOUT"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi took too long to connect.")});
    };
    m_handshakeTimer.start(m_timings.dictation.connect);
    m_socket->open(request);
}

void ServerLink::send(const QJsonObject &message) {
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState)
        m_socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void ServerLink::send(const QByteArray &packet) {
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState)
        m_socket->sendBinaryMessage(packet);
}

void ServerLink::close(const QString &reason) {
    QWebSocket *socket = std::exchange(m_socket, nullptr);
    if (!socket)
        return;
    socket->disconnect(this);
    if (socket->state() != QAbstractSocket::ConnectedState) {
        socket->abort();
        socket->deleteLater();
        return;
    }
    socket->setParent(nullptr);
    connect(socket, &QWebSocket::disconnected, socket, &QObject::deleteLater);
    socket->close(QWebSocketProtocol::CloseCodeNormal, reason);
}

void ServerLink::onText(const QString &text) {
    const ServerMessage received = parseServerMessage(QJsonDocument::fromJson(text.toUtf8()).object());
    switch (received.kind) {
    case ServerMessage::Kind::Ack:
        onAck(received);
        break;
    case ServerMessage::Kind::Ready:
        onReady(received);
        break;
    case ServerMessage::Kind::Pong:
        m_missedPongs = 0;
        m_pongTimer.stop();
        break;
    case ServerMessage::Kind::AuthRefreshAck:
        m_renewAckTimer.stop();
        if (received.refused)
            emit failed(u"UNAUTHORIZED"_s,
                        {QT_TRANSLATE_NOOP("Kivi", "Your Sarvam session expired. Sign in again.")});
        break;
    default:
        emit message(received);
    }
}

void ServerLink::onAck(const ServerMessage &ack) {
    if (m_acknowledged)
        return;
    m_acknowledged = true;
    m_handshakeTimer.stop();
    if (!ack.audioProtocols.contains(QLatin1StringView(kAudioProtocol))) {
        emit failed(u"UNSUPPORTED_AUDIO"_s,
                    {QT_TRANSLATE_NOOP("Kivi", "Kivi did not offer the streaming audio protocol.")});
        return;
    }
    send(m_setup.context(ack.sessionId));
    m_handshakeExpired = [this] {
        emit lost(u"READY_TIMEOUT"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi did not confirm the audio session.")});
    };
    m_handshakeTimer.start(m_timings.dictation.ready);
    m_pingTimer.start();
    m_renewTimer.start();
}

void ServerLink::onReady(const ServerMessage &confirmed) {
    if (m_ready)
        return;
    if (!m_acknowledged) {
        emit failed(u"PROTOCOL_ERROR"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi sent an unexpected ready message.")});
        return;
    }
    m_handshakeTimer.stop();
    if (confirmed.audioProtocol != QLatin1StringView(kAudioProtocol)
        || confirmed.socketGeneration != m_setup.generation || confirmed.replayFromSequence != 0) {
        emit failed(u"ADDRESSED_READY_MISMATCH"_s,
                    {QT_TRANSLATE_NOOP("Kivi", "Kivi did not confirm the streaming audio session.")});
        return;
    }
    m_ready = true;
    emit ready();
}

void ServerLink::onSocketError() {
    const QString why = m_socket->errorString();
    // QWebSocket keeps the HTTP status to itself, and words a 401 as a missing password.
    const bool refused = why.contains("WWW-Authenticate"_L1) || why.contains("Host requires authentication"_L1)
                         || why.contains("status code: 401"_L1) || why.contains("status code: 403"_L1);
    if (refused)
        emit failed(u"UNAUTHORIZED"_s,
                    {QT_TRANSLATE_NOOP("Kivi", "Your Sarvam session was rejected. Sign in again.")});
    else
        emit lost(u"WS_ERROR"_s, why.isEmpty() ? Message{QT_TRANSLATE_NOOP("Kivi", "Could not connect to Kivi.")}
                                               : Message::text(why));
}

void ServerLink::ping() {
    send(QJsonObject{{"type"_L1, "ping"_L1}});
    m_pongTimer.start(m_timings.dictation.pong);
}

void ServerLink::onPongMissing() {
    if (++m_missedPongs >= 2)
        emit lost(u"PONG_TIMEOUT"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi stopped answering.")});
    else
        ping();
}

void ServerLink::renewToken() {
    m_setup.refreshBearer(this, [this](bool ok, const QString &bearer, const QString &error) {
        if (!ok) {
            emit failed(u"UNAUTHORIZED"_s,
                        error.isEmpty()
                            ? Message{QT_TRANSLATE_NOOP("Kivi", "Your Sarvam session expired. Sign in again.")}
                            : Message::text(error));
            return;
        }
        send(QJsonObject{{"type"_L1, "auth_refresh"_L1}, {"token"_L1, bearer}});
        m_renewAckTimer.start(m_timings.dictation.authAck);
    });
}

} // namespace kivi::take
