#include "ui/tray/tray_lifecycle.h"

#include "core/paths.h"
#include "core/timings.h"
#include "ipc/client.h"

#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>

#include <memory>

namespace kivi::ui {

void QuitSequence::run() {
    if (m_started)
        return;
    m_started = true;
    for (const auto *step : {&m_steps.cancelActiveTake, &m_steps.flushState, &m_steps.stopClipboardCapture,
                             &m_steps.stopPill, &m_steps.releaseHotkeys, &m_steps.stopGui}) {
        if (*step)
            (*step)();
    }
    const auto exit = m_steps.exit;
    if (!m_steps.stopService) {
        if (exit)
            exit(0);
        return;
    }
    m_steps.stopService([exit] {
        if (exit)
            exit(0);
    });
}

void shutdownService(QObject *context, std::function<void(bool accepted)> done) {
    if (!QFileInfo::exists(KiviPaths::socketPath())) {
        if (done)
            done(true);
        return;
    }
    auto *client = new kivi::ipc::Client(QStringLiteral("tray"), context);
    auto *timer = new QTimer(client);
    timer->setSingleShot(true);
    timer->setInterval(Kivi::kTimings.ipc.reply);
    const auto finished = std::make_shared<bool>(false);
    const auto finish = [client, done = std::move(done), finished](bool accepted) {
        if (*finished)
            return;
        *finished = true;
        if (done)
            done(accepted);
        client->deleteLater();
    };
    QObject::connect(timer, &QTimer::timeout, client, [finish] { finish(false); });
    QObject::connect(client, &kivi::ipc::Client::connectedChanged, client, [client, finish] {
        if (!client->connected())
            return;
        client->request(QStringLiteral("shutdown"), {}, client,
                        [finish](bool ok, const QJsonObject &, const Message &) { finish(ok); });
    });
    timer->start();
    client->connectToService();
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

} // namespace kivi::ui
