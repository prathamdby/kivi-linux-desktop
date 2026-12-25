#pragma once

#include <QObject>
#include <QPointer>

#include <functional>

class QWindow;

// What quitting and closing mean once Kivi has a tray.
namespace kivi::ui {

// Quitting Kivi stops all of it, in this order. An unset step is one with
// nothing to stop.
struct QuitSteps {
    // Nothing is inserted, and the take's audio is kept for retry.
    std::function<void()> cancelActiveTake;
    std::function<void()> flushState; // clipboard history and settings
    std::function<void()> stopClipboardCapture;
    std::function<void()> stopPill;
    std::function<void()> releaseHotkeys;
    std::function<void()> stopGui; // popover, window and tray icon
    // Exit runs from this callback, after the service has stopped.
    std::function<void(std::function<void()>)> stopService;
    std::function<void(int code)> exit;
};

class QuitSequence {
public:
    explicit QuitSequence(QuitSteps steps) : m_steps(std::move(steps)) {}

    // Only the first call does anything.
    void run();

private:
    QuitSteps m_steps;
    bool m_started = false;
};

// Asks the service to shut down through the ipc client. `done` runs when the
// service replies or the connection closes. A service that is not running has
// nothing to stop, so `done(true)` runs at once. A wait that runs out reports
// false.
void shutdownService(QObject *context, std::function<void(bool accepted)> done);

// Closing the window hides it while there is a tray to bring it back from, and
// quits the window's process where there is none. The service keeps running
// either way, so the talk key still works.
class CloseToTray : public QObject {
    Q_OBJECT
public:
    CloseToTray(QWindow *window, std::function<bool()> trayAvailable, std::function<void()> quitGui,
                QObject *parent = nullptr);

    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    std::function<bool()> m_trayAvailable;
    std::function<void()> m_quitGui;
};

} // namespace kivi::ui
