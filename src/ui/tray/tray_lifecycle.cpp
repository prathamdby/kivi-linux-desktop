#include "ui/tray/tray_lifecycle.h"

#include "core/paths.h"
#include "core/timings.h"
#include "ipc/control.h"

#include <QEvent>
#include <QGuiApplication>
#include <QLocalSocket>
#include <QWindow>

namespace Kivi::Tray {

void QuitSequence::run() {
    if (m_started)
        return;
    m_started = true;
    for (const auto *step : {&m_steps.cancelActiveTake, &m_steps.flushState, &m_steps.stopClipboardCapture,
                             &m_steps.stopPill, &m_steps.releaseHotkeys, &m_steps.stopGui, &m_steps.stopService}) {
        if (*step)
            (*step)();
    }
    if (m_steps.exit)
        m_steps.exit(0);
}

bool shutdownService() {
    QLocalSocket probe;
    probe.connectToServer(KiviPaths::socketPath());
    if (!probe.waitForConnected(Kivi::kTimings.ipc.connect))
        return true;
    probe.disconnectFromServer();
    bool ok = false;
    KiviControl::requestSync(QStringLiteral("shutdown"), {}, &ok);
    return ok;
}

CloseToTray::CloseToTray(QWindow *window, std::function<bool()> trayAvailable, std::function<void()> quitGui,
                         QObject *parent)
    : QObject(parent), m_trayAvailable(std::move(trayAvailable)), m_quitGui(std::move(quitGui)) {
    // Hiding the popover or the window must not end a resident process.
    QGuiApplication::setQuitOnLastWindowClosed(false);
    window->installEventFilter(this);
}

bool CloseToTray::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::Close)
        return QObject::eventFilter(watched, event);
    if (m_trayAvailable()) {
        event->ignore();
        static_cast<QWindow *>(watched)->hide();
        return true;
    }
    m_quitGui();
    return false;
}

} // namespace Kivi::Tray
