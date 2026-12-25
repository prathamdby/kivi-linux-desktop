#include "ipc/control.h"

#include "core/paths.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QThread>

namespace KiviControl {

namespace {

bool canConnect(int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(KiviPaths::socketPath());
    return socket.waitForConnected(timeoutMs);
}

} // namespace

bool startDaemon() {
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--daemon")});
}

bool ensureDaemon(QString *error) {
    if (canConnect(Kivi::kTimings.ipc.startProbe))
        return true;
    if (!startDaemon()) {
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
    if (!socket.waitForConnected(Kivi::kTimings.ipc.connect)) {
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("error"), QStringLiteral("Kivi is not running.")}};
    }
    QJsonObject request{{QStringLiteral("id"), 1}, {QStringLiteral("command"), command}};
    for (auto it = arguments.begin(); it != arguments.end(); ++it)
        request.insert(it.key(), it.value());
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    socket.flush();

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
        int newline = -1;
        while ((newline = buffer.indexOf('\n')) >= 0) {
            const QByteArray line = buffer.left(newline).trimmed();
            buffer.remove(0, newline + 1);
            if (line.isEmpty())
                continue;
            const QJsonDocument document = QJsonDocument::fromJson(line);
            if (!document.isObject())
                continue;
            const QJsonObject object = document.object();
            if (object.contains(QStringLiteral("event")) || !object.contains(QStringLiteral("id")))
                continue;
            if (ok)
                *ok = object.value(QStringLiteral("ok")).toBool();
            return object;
        }
    }
    return QJsonObject{{QStringLiteral("ok"), false},
                       {QStringLiteral("error"), QStringLiteral("Kivi did not answer.")}};
}

} // namespace KiviControl
