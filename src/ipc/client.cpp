#include "ipc/client.h"

#include <QCoreApplication>
#include <QVersionNumber>

#include "core/handover.h"
#include "core/message.h"
#include "core/paths.h"
#include "ipc/peer.h"

using namespace Qt::StringLiterals;

namespace kivi::ipc {
namespace {

bool idle(const QJsonObject &event) { return serviceIsIdle(event.value(u"state"_s).toObject()); }

// The service of an earlier release has no `shutdown`, so it gets SIGTERM.
bool terminatePeer(const QLocalSocket &socket) { return terminateKivi(peerProcess(socket)); }

QString notRunning() { return QCoreApplication::translate("Kivi", QT_TRANSLATE_NOOP("Kivi", "Kivi is not running.")); }

} // namespace

Client::Client(const QString &role, QObject *parent) : QObject(parent), m_role(role) {
    m_reconnect.setInterval(Kivi::kTimings.ipc.windowReconnect);
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        if (m_wanted && !m_attached && m_socket.state() == QLocalSocket::UnconnectedState) {
            m_socket.connectToServer(KiviPaths::socketPath());
            if (m_socket.state() == QLocalSocket::UnconnectedState)
                startService();
        }
    });
    m_settle.setSingleShot(true);
    connect(&m_settle, &QTimer::timeout, this, &Client::replace);
    connect(&m_socket, &QLocalSocket::connected, this, &Client::socketConnected);
    connect(&m_socket, &QLocalSocket::disconnected, this, &Client::socketLost);
    connect(&m_socket, &QLocalSocket::errorOccurred, this, &Client::socketLost);
    connect(&m_socket, &QLocalSocket::readyRead, this, &Client::read);
}

Client::~Client() {
    m_socket.disconnect(this);
    m_socket.abort();
}

void Client::keepServiceRunning(std::function<bool()> start, int retryMs, int settleMs) {
    m_settle.setInterval(settleMs);
    m_start = std::move(start);
    m_retryMs = retryMs;
    m_reconnect.setInterval(qMin(Kivi::kTimings.ipc.windowReconnect, retryMs));
}

void Client::connectToService() {
    m_wanted = true;
    if (m_socket.state() == QLocalSocket::UnconnectedState)
        m_socket.connectToServer(KiviPaths::socketPath());
    else if (m_socket.state() == QLocalSocket::ConnectedState)
        m_reconnect.stop();
}

void Client::request(const QString &command, const QJsonObject &params, QObject *context, Reply reply) {
    if (!m_connected) {
        if (reply)
            reply(false, {}, Message::text(m_outdated ? kivi::core::shown(updatedMessage())
                                                      : notRunning()));
        return;
    }
    const int id = send(command, params);
    if (reply)
        m_pending.insert(id, Pending{context != nullptr, context, std::move(reply)});
}

int Client::send(const QString &command, const QJsonObject &params) {
    QJsonObject object = params;
    object.insert(u"id"_s, ++m_nextId);
    object.insert(u"command"_s, command);
    writeLine(m_socket, object);
    return m_nextId;
}

void Client::socketConnected() {
    m_attached = true;
    m_connectedFor.start();
    m_reconnect.stop();
    if (m_startRefused) {
        m_startRefused = false;
        emit connectedChanged();
    }
    m_helloId = send(u"hello"_s, {{u"protocol"_s, kProtocol},
                                               {u"version"_s, QCoreApplication::applicationVersion()},
                                               {u"role"_s, m_role}});
}

void Client::socketLost() {
    if (m_wanted && !m_reconnect.isActive())
        m_reconnect.start();
    if (!m_attached)
        return;
    m_attached = false;
    const bool was = m_connected;
    m_connected = false;
    m_older = Older::No;
    m_settle.stop();
    m_buffer.clear();
    m_state = {};
    if (m_connectedFor.hasExpired(longestWaitMs())) {
        m_starts = 0;
        m_nextStart = QDeadlineTimer();
    }
    const auto pending = std::exchange(m_pending, {});
    for (const Pending &request : pending) {
        if (!request.bound || request.context)
            request.reply(false, {}, Message::text(notRunning()));
    }
    if (was)
        emit connectedChanged();
}

void Client::startService() {
    if (!m_start || !m_nextStart.hasExpired())
        return;
    m_nextStart.setRemainingTime(qMin(m_retryMs << qMin(m_starts, 4), longestWaitMs()));
    ++m_starts;
    if (m_keepIncognito)
        qputenv(kIncognitoVariable, "1");
    m_startRefused = !m_start();
    qunsetenv(kIncognitoVariable);
    emit connectedChanged();
}

void Client::read() {
    m_buffer.append(m_socket.readAll());
    const QList<QJsonObject> lines = takeLines(m_buffer);
    const QPointer<Client> alive(this); // a reply may destroy the client
    for (const QJsonObject &line : lines) {
        if (!alive)
            return;
        receive(line);
    }
}

void Client::receive(const QJsonObject &object) {
    const QString topic = object.value(u"event"_s).toString();
    if (!topic.isEmpty()) {
        if (topic == "state"_L1)
            m_state = object;
        // While an older service finishes its work, the window shows its state.
        if (m_connected || (m_older != Older::No && topic == "state"_L1))
            emit event(topic, object);
        if (topic == "state"_L1)
            watchForIdle();
        return;
    }
    const int id = object.value(u"id"_s).toInt();
    if (id == m_helloId) {
        greeted(object);
        return;
    }
    const Pending request = m_pending.take(id);
    if (!request.reply || (request.bound && !request.context))
        return;
    const bool ok = object.value(u"ok"_s).toBool();
    request.reply(ok, object.value(u"result"_s).toObject(),
                  ok ? Message{} : Message::text(shownError(object)));
}

void Client::greeted(const QJsonObject &reply) {
    // A service from before protocol 2 does not know `hello`.
    const bool known = reply.value(u"ok"_s).toBool();
    const QJsonObject result = reply.value(u"result"_s).toObject();
    const int protocol = known ? result.value(u"protocol"_s).toInt() : 1;
    const auto theirs = QVersionNumber::fromString(result.value(u"version"_s).toString());
    const auto ours = QVersionNumber::fromString(QCoreApplication::applicationVersion());
    const bool newer = known && (protocol > kProtocol || (protocol == kProtocol && theirs > ours));
    const bool older = !newer && (protocol < kProtocol || theirs < ours);
    const bool wrongDisplay = !newer && servesAnotherDisplay(peerProcess(m_socket));

    const bool wasOutdated = std::exchange(m_outdated, newer);
    if (newer) {
        emit serviceIsNewer();
    } else if ((older || wrongDisplay) && m_start && m_role == "window"_L1 && !m_replaced) {
        m_older = known ? Older::Shutdown : Older::Signal;
        emit connectedChanged();
        if (!m_state.isEmpty())
            emit event(u"state"_s, m_state);
        watchForIdle();
    } else {
        m_connected = protocol == kProtocol;
    }
    if (m_connected) {
        m_replaced = false;
        if (std::exchange(m_keepIncognito, false))
            send(u"settings_set"_s,
                 {{u"settings"_s, QJsonObject{{u"incognito"_s, true}}}});
    }
    if (m_connected || wasOutdated != m_outdated)
        emit connectedChanged();
}

// A service says it is idle between two retries and just before it pastes, so it
// has to stay idle for a moment.
void Client::watchForIdle() {
    if ((m_older != Older::Shutdown && m_older != Older::Signal) || !idle(m_state))
        m_settle.stop();
    else if (!m_settle.isActive())
        m_settle.start();
}

void Client::replace() {
    const Older how = std::exchange(m_older, Older::Leaving);
    if (how == Older::Shutdown)
        send(u"shutdown"_s, {});
    else if (!terminatePeer(m_socket))
        return;
    m_keepIncognito = m_state.value(u"state"_s)
                          .toObject()
                          .value(u"settings"_s)
                          .toObject()
                          .value(u"incognito"_s)
                          .toBool();
    m_replaced = true;
    m_starts = 0;
    m_nextStart = QDeadlineTimer();
}

} // namespace kivi::ipc
