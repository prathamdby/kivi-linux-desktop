#include "ipc/peer.h"

#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace kivi::ipc {
namespace {

QString programOf(qint64 pid) {
    // Fails for another user's process, so it also proves whose it is.
    QString program = QFile::symLinkTarget(u"/proc/%1/exe"_s.arg(pid));
    if (program.endsWith(" (deleted)"_L1))
        program.chop(10);
    return QFileInfo(program).fileName();
}

bool startedWith(qint64 pid, const QByteArray &argument) {
    QFile commandLine(u"/proc/%1/cmdline"_s.arg(pid));
    return commandLine.open(QIODevice::ReadOnly) && commandLine.readAll().split('\0').contains(argument);
}

QByteArray variable(const QByteArray &environment, const char *name) {
    const QByteArray key = QByteArray(name) + '=';
    for (const QByteArray &entry : environment.split('\0')) {
        if (entry.startsWith(key))
            return entry.sliced(key.size());
    }
    return {};
}

} // namespace

qint64 peerProcess(const QLocalSocket &socket) {
    ucred peer{};
    socklen_t size = sizeof(peer);
    if (::getsockopt(int(socket.socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0
        || peer.uid != ::getuid())
        return 0;
    return peer.pid;
}

bool terminateKivi(qint64 pid, const QByteArray &argument) {
    if (pid <= 1 || pid == ::getpid() || programOf(pid) != "kivi"_L1)
        return false;
    if (!argument.isEmpty() && !startedWith(pid, argument))
        return false;
    return ::kill(pid_t(pid), SIGTERM) == 0;
}

bool servesAnotherDisplay(qint64 pid) {
    const QByteArray wayland = qgetenv("WAYLAND_DISPLAY");
    const QByteArray x11 = qgetenv("DISPLAY");
    QFile environment(u"/proc/%1/environ"_s.arg(pid));
    if ((wayland.isEmpty() && x11.isEmpty()) || pid <= 0 || !environment.open(QIODevice::ReadOnly))
        return false;
    const QByteArray theirs = environment.readAll();
    return variable(theirs, "WAYLAND_DISPLAY") != wayland || variable(theirs, "DISPLAY") != x11;
}

} // namespace kivi::ipc
