#pragma once

#include "core/timings.h"
#include "core/types.h"
#include "ipc/protocol.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <functional>


namespace kivi::ipc {

// The window's and the pill's connection to the service.
class Client : public QObject {
    Q_OBJECT

public:
    explicit Client(const QString &role = QStringLiteral("window"), QObject *parent = nullptr);
    ~Client() override;

    // Starts the service whenever none answers, and lets a window replace an older
    // one, or one on another display, once it has been idle for `settleMs`.
    void keepServiceRunning(std::function<bool()> start, int retryMs = Kivi::kTimings.ipc.serviceRestart,
                            int settleMs = Kivi::kTimings.ipc.replaceSettle);
    void connectToService();
    bool connected() const { return m_connected; } // and past the handshake
    // There is state to show: connected, or an older service is finishing its work.
    bool showing() const { return m_connected || m_older != Older::No; }
    bool serviceFailed() const { return !m_connected && (m_startRefused || m_starts > 1); }
    bool outdated() const { return m_outdated; } // this process is older than the service
    // When not connected, replies at once. The reply is dropped with `context`.
    void request(const QString &command, const QJsonObject &params, QObject *context, Reply reply);

signals:
    void event(const QString &topic, const QJsonObject &payload); // the line as received
    void connectedChanged();                                      // also when serviceFailed() or outdated() change
    void serviceIsNewer();

private:
    struct Pending {
        bool bound = false;
        QPointer<QObject> context;
        Reply reply;
    };
    // An older service that is replaced once it is idle.
    enum class Older { No, Shutdown, Signal, Leaving };

    void socketConnected();
    void socketLost();
    void read();
    void receive(const QJsonObject &object);
    void greeted(const QJsonObject &reply);
    void watchForIdle();
    void replace();
    void startService();
    int send(const QString &command, const QJsonObject &params);
    int longestWaitMs() const { return m_retryMs * Kivi::kTimings.ipc.serviceRestartLongestFactor; }

    const QString m_role;
    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_reconnect;
    QTimer m_settle;
    std::function<bool()> m_start;
    int m_retryMs = Kivi::kTimings.ipc.serviceRestart;
    int m_starts = 0;
    QDeadlineTimer m_nextStart;
    QElapsedTimer m_connectedFor;
    QHash<int, Pending> m_pending;
    QJsonObject m_state; // the last `state` event
    int m_nextId = 0;
    int m_helloId = 0;
    Older m_older = Older::No;
    bool m_wanted = false;
    bool m_attached = false; // the socket is up
    bool m_connected = false;
    bool m_outdated = false;
    bool m_startRefused = false;
    bool m_replaced = false; // one replacement at a time, so a stale install cannot loop
    bool m_keepIncognito = false;
};

} // namespace kivi::ipc
