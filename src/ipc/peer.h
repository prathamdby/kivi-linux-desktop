#pragma once

#include <QByteArray>
#include <QtGlobal>

class QLocalSocket;

namespace kivi::ipc {

// The process at the other end of the socket, or 0 when it is not this user's.
qint64 peerProcess(const QLocalSocket &socket);

// Sends SIGTERM to `pid` only when it proves to be this user's `kivi`, started
// with `argument` when one is given.
bool terminateKivi(qint64 pid, const QByteArray &argument = {});

} // namespace kivi::ipc
