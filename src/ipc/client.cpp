#include "ipc/client.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QVersionNumber>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

#include "core/paths.h"

namespace kivi::ipc {
namespace {

bool idle(const QJsonObject &event) {
    const QJsonObject state = event.value(QStringLiteral("state")).toObject();
    return state.value(QStringLiteral("phase")).toString() == QLatin1String("idle")
           && !state.value(QStringLiteral("retrying")).toBool() && !state.value(QStringLiteral("busy")).toBool()
           && !state.value(QStringLiteral("oauthPending")).toBool();
}

// The service of an earlier release has no `shutdown`, so it gets SIGTERM, but
// only once the socket's other end proves to be this user's kivi.
bool terminatePeer(const QLocalSocket &socket) {
    ucred peer{};
    socklen_t size = sizeof(peer);
    if (::getsockopt(int(socket.socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0
        || peer.uid != ::getuid() || peer.pid <= 1)
        return false;
    char target[4096];
    const ssize_t length = ::readlink(QByteArray("/proc/" + QByteArray::number(peer.pid) + "/exe").constData(), target,
                                      sizeof(target));
    if (length <= 0)
        return false;
    QString program = QString::fromLocal8Bit(target, int(length));
    if (program.endsWith(QLatin1String(" (deleted)")))
        program.chop(10);
    return QFileInfo(program).fileName() == QLatin1String("kivi") && ::kill(peer.pid, SIGTERM) == 0;
}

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
    m_settle.setInterval(Kivi::kTimings.ipc.replaceSettle);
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

void Client::keepServiceRunning(std::function<bool()> start, int retryMs) {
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
            reply(false, {}, Message::text(m_outdated ? QCoreApplication::translate("Kivi", updatedMessage().source)
                                                      : notRunning()));
        return;
    }
    const int id = send(command, params);
    if (reply)
        m_pending.insert(id, Pending{context != nullptr, context, std::move(reply)});
}

int Client::send(const QString &command, const QJsonObject &params) {
    QJsonObject object = params;
    object.insert(QStringLiteral("id"), ++m_nextId);
    object.insert(QStringLiteral("command"), command);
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
    m_helloId = send(QStringLiteral("hello"), {{QStringLiteral("protocol"), kProtocol},
                                               {QStringLiteral("version"), QCoreApplication::applicationVersion()},
                                               {QStringLiteral("role"), m_role}});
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
    m_startRefused = !m_start();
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
    const QString topic = object.value(QStringLiteral("event")).toString();
    if (!topic.isEmpty()) {
        if (topic == QLatin1String("state"))
            m_state = object;
        // While an older service finishes its work, the window shows its state.
        if (m_connected || (m_older != Older::No && topic == QLatin1String("state")))
            emit event(topic, object);
        if (topic == QLatin1String("state"))
            watchForIdle();
        return;
    }
    const int id = object.value(QStringLiteral("id")).toInt();
    if (id == m_helloId) {
        greeted(object);
        return;
    }
    const Pending request = m_pending.take(id);
    if (!request.reply || (request.bound && !request.context))
        return;
    const bool ok = object.value(QStringLiteral("ok")).toBool();
    request.reply(ok, object.value(QStringLiteral("result")).toObject(),
                  ok ? Message{} : Message::text(shownError(object)));
}

void Client::greeted(const QJsonObject &reply) {
    // A service from before protocol 2 does not know `hello`.
    const bool known = reply.value(QStringLiteral("ok")).toBool();
    const QJsonObject result = reply.value(QStringLiteral("result")).toObject();
    const int protocol = known ? result.value(QStringLiteral("protocol")).toInt() : 1;
    const auto theirs = QVersionNumber::fromString(result.value(QStringLiteral("version")).toString());
    const auto ours = QVersionNumber::fromString(QCoreApplication::applicationVersion());
    const bool newer = known && (protocol > kProtocol || (protocol == kProtocol && theirs > ours));
    const bool older = !newer && (protocol < kProtocol || theirs < ours);

    const bool wasOutdated = std::exchange(m_outdated, newer);
    if (newer) {
        emit serviceIsNewer();
    } else if (older && m_start && m_role == QLatin1String("window") && !m_replaced) {
        m_older = known ? Older::Shutdown : Older::Signal;
        if (!m_state.isEmpty())
            emit event(QStringLiteral("state"), m_state);
        watchForIdle();
    } else {
        m_connected = protocol == kProtocol;
    }
    if (m_connected) {
        m_replaced = false;
        if (std::exchange(m_keepIncognito, false))
            send(QStringLiteral("settings_set"),
                 {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("incognito"), true}}}});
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
        send(QStringLiteral("shutdown"), {});
    else if (!terminatePeer(m_socket))
        return;
    m_keepIncognito = m_state.value(QStringLiteral("state"))
                          .toObject()
                          .value(QStringLiteral("settings"))
                          .toObject()
                          .value(QStringLiteral("incognito"))
                          .toBool();
    m_replaced = true;
    m_starts = 0;
    m_nextStart = QDeadlineTimer();
}

} // namespace kivi::ipc
