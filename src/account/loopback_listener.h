#pragma once

#include "core/endpoints.h"

#include <QTcpServer>
#include <QUrl>
#include <functional>

namespace kivi::account {

// The page the browser comes back to after Google sign-in, on this machine only.
class LoopbackListener : public QObject {
public:
    // Connections live under `keeper`, so the page still reaches the browser
    // when the listener is gone.
    LoopbackListener(QObject *keeper, QObject *parent);

    bool listen(const Kivi::Endpoints &endpoints);
    void close() { m_server.close(); }

    std::function<void(const QUrl &)> onCallback;

private:
    void accept();

    QTcpServer m_server;
    QObject *m_keeper;
    QByteArray m_base;
};

} // namespace kivi::account
