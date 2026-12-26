#include "desktop/loop.h"

#include "core/timings.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>
#include <QTimer>

namespace kivi::desktop {

bool waitUntil(const std::function<bool()> &done, int timeoutMs) {
    QElapsedTimer clock;
    clock.start();
    serveNow();
    while (!done()) {
        const qint64 left = timeoutMs - clock.elapsed();
        if (left <= 0)
            return false;
        // The timer bounds the sleep when no event arrives.
        QTimer wake;
        wake.setSingleShot(true);
        wake.start(int(qMin<qint64>(left, Kivi::kTimings.desktop.loopSlice)));
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }
    return true;
}

void serveFor(int ms) {
    waitUntil([] { return false; }, ms);
}

void serveNow() {
    QCoreApplication::processEvents(QEventLoop::AllEvents);
}

std::optional<QByteArray> run(const QString &program, const QStringList &arguments, int timeoutMs,
                              const QByteArray &input) {
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForStarted(timeoutMs))
        return std::nullopt;
    if (!input.isNull())
        process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(Kivi::kTimings.desktop.commandKill);
        return std::nullopt;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return std::nullopt;
    return process.readAllStandardOutput();
}

} // namespace kivi::desktop
