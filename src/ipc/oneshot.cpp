#include "ipc/oneshot.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLocalSocket>
#include <QProcess>
#include <QThread>

#include "core/paths.h"
#include "ipc/protocol.h"

namespace kivi::ipc {
namespace {

bool canConnect(int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    return socket.waitForConnected(timeoutMs);
}

QJsonObject failure(const char *error) {
    return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QString::fromLatin1(error)}};
}

} // namespace

bool startService() {
    // Without this the service holds the caller's output open, and a script that
    // reads `kivi --status` never sees it end.
    QProcess service;
    service.setProgram(QCoreApplication::applicationFilePath());
    service.setArguments({QStringLiteral("--daemon")});
    service.setStandardInputFile(QProcess::nullDevice());
    service.setStandardOutputFile(QProcess::nullDevice());
    service.setStandardErrorFile(QProcess::nullDevice());
    return service.startDetached();
}

bool ensureService(QString *error) {
    if (canConnect(Kivi::kTimings.ipc.startProbe))
        return true;
    if (!startService()) {
        if (error)
            *error = QStringLiteral("Could not start the Kivi service.");
        return false;
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < Kivi::kTimings.ipc.startWait) {
        QThread::msleep(Kivi::kTimings.ipc.startPoll);
        if (canConnect(Kivi::kTimings.ipc.startPollProbe))
            return true;
    }
    if (error)
        *error = QStringLiteral("The Kivi service did not start.");
    return false;
}

QJsonObject requestSync(const QString &command, const QJsonObject &arguments, bool *ok, int timeoutMs) {
    if (ok)
        *ok = false;
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    if (!socket.waitForConnected(Kivi::kTimings.ipc.connect))
        return failure("Kivi is not running.");
    QJsonObject request = arguments;
    request.insert(QStringLiteral("id"), 1);
    request.insert(QStringLiteral("command"), command);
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
            if (line.contains(QStringLiteral("event")) || !line.contains(QStringLiteral("id")))
                continue;
            if (ok)
                *ok = line.value(QStringLiteral("ok")).toBool();
            return line;
        }
    }
    return failure("Kivi did not answer.");
}

} // namespace kivi::ipc
