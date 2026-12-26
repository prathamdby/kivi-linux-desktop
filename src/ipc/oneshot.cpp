#include "ipc/oneshot.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalSocket>
#include <QProcess>
#include <QThread>

#include "core/paths.h"
#include "ipc/peer.h"
#include "ipc/protocol.h"

using namespace Qt::StringLiterals;

namespace kivi::ipc {
namespace {

bool canConnect(int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    return socket.waitForConnected(timeoutMs);
}

QJsonObject failure(const char *error) {
    return QJsonObject{{u"ok"_s, false}, {u"error"_s, QString::fromLatin1(error)}};
}

bool waitForService() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < Kivi::kTimings.ipc.startWait) {
        QThread::msleep(Kivi::kTimings.ipc.startPoll);
        if (canConnect(Kivi::kTimings.ipc.startPollProbe))
            return true;
    }
    return false;
}

bool startAndWait(QString *error) {
    if (!startService()) {
        if (error)
            *error = u"Could not start the Kivi service."_s;
        return false;
    }
    if (waitForService())
        return true;
    if (error)
        *error = u"The Kivi service did not start."_s;
    return false;
}

qint64 servicePid() {
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    return socket.waitForConnected(Kivi::kTimings.ipc.connect) ? peerProcess(socket) : 0;
}

// Gone, or a zombie nobody has reaped: either way it holds no lock any more.
bool exited(qint64 pid) {
    QFile stat(u"/proc/%1/stat"_s.arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return true;
    const QByteArray line = stat.readAll();
    return line.mid(line.lastIndexOf(')') + 2).startsWith('Z');
}

// A service from before protocol 2 does not know `shutdown`, so it gets SIGTERM.
bool stopService(qint64 pid) {
    bool accepted = false;
    requestSync(u"shutdown"_s, {}, &accepted);
    if (!accepted && !terminateKivi(pid))
        return false;
    QElapsedTimer timer;
    timer.start();
    while (!exited(pid) && timer.elapsed() < Kivi::kTimings.ipc.startWait)
        QThread::msleep(Kivi::kTimings.ipc.startPoll);
    return exited(pid);
}

// Only an idle service is replaced, so a hold-to-talk release still finds its take.
bool mayMove(qint64 pid) {
    if (!servesAnotherDisplay(pid))
        return false;
    bool ok = false;
    const QJsonObject status = requestSync(u"status"_s, {}, &ok);
    return ok && serviceIsIdle(status.value(u"result"_s).toObject());
}

} // namespace

bool startService() {
    // Without this the service holds the caller's output open, and a script that
    // reads `kivi --status` never sees it end.
    QProcess service;
    service.setProgram(QCoreApplication::applicationFilePath());
    service.setArguments({u"--daemon"_s});
    service.setStandardInputFile(QProcess::nullDevice());
    service.setStandardOutputFile(QProcess::nullDevice());
    service.setStandardErrorFile(QProcess::nullDevice());
    return service.startDetached();
}

bool ensureService(QString *error) {
    if (canConnect(Kivi::kTimings.ipc.startProbe)) {
        const qint64 pid = servicePid();
        if (!mayMove(pid) || !stopService(pid))
            return true;
    }
    return startAndWait(error);
}

QJsonObject requestSync(const QString &command, const QJsonObject &arguments, bool *ok, int timeoutMs) {
    if (ok)
        *ok = false;
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    if (!socket.waitForConnected(Kivi::kTimings.ipc.connect))
        return failure("Kivi is not running.");
    QJsonObject request = arguments;
    request.insert(u"id"_s, 1);
    request.insert(u"command"_s, command);
    writeLine(socket, request);

    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (socket.bytesAvailable() == 0 && socket.state() == QLocalSocket::ConnectedState)
            socket.waitForReadyRead(Kivi::kTimings.ipc.replySlice);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (socket.state() != QLocalSocket::ConnectedState && socket.bytesAvailable() == 0)
            break;
        buffer.append(socket.readAll());
        const QList<QJsonObject> lines = takeLines(buffer);
        for (const QJsonObject &line : lines) {
            if (line.contains(u"event"_s) || !line.contains(u"id"_s))
                continue;
            if (ok)
                *ok = line.value(u"ok"_s).toBool();
            return line;
        }
    }
    return failure("Kivi did not answer.");
}

} // namespace kivi::ipc
