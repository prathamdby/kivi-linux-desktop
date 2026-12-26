#pragma once

#include "core/timings.h"
#include "desktop/compositor/compositor.h"
#include "desktop/pill/surface.h"
#include "ui/pill.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QLockFile>
#include <QScreen>
#include <QThread>
#include <QWindow>

#include <memory>

class QQuickWindow;

namespace kivi::ui {

// The screen the compositor names, or the primary screen when it names none.
inline QScreen *screenForOutput(kivi::desktop::Compositor &compositor) {
    const QString name = compositor.focusedOutput();
    if (!name.isEmpty()) {
        for (QScreen *screen : QGuiApplication::screens()) {
            if (screen && screen->name() == name)
                return screen;
        }
    }
    if (QScreen *primary = QGuiApplication::primaryScreen())
        return primary;
    const QList<QScreen *> screens = QGuiApplication::screens();
    return screens.isEmpty() ? nullptr : screens.constFirst();
}

// Puts the pill on the focused screen and moves it when that screen changes.
class PillPlacement : public QObject {
public:
    PillPlacement(QWindow *window, kivi::desktop::PillSurface &surface, kivi::desktop::Compositor &compositor,
                  QObject *parent = nullptr)
        : QObject(parent), m_window(window), m_surface(surface), m_compositor(compositor) {
        connect(&m_compositor, &kivi::desktop::Compositor::focusedOutputChanged, this, [this] { apply(); });
    }

    void setLayout(bool top, double scale) {
        if (m_placed && m_top == top && m_scale == scale)
            return;
        m_top = top;
        m_scale = scale;
        apply();
    }

    bool top() const { return m_top; }
    double scale() const { return m_scale; }

private:
    void apply() {
        if (!m_window)
            return;
        QScreen *screen = screenForOutput(m_compositor);
        if (!screen)
            return;
        m_placed = true;
        const QSize size = KiviPill::windowSize(m_scale);
        m_surface.place(screen, m_top, size, KiviPill::layerMargins(m_scale, m_top, screen->geometry().width()));
    }

    QWindow *m_window = nullptr;
    kivi::desktop::PillSurface &m_surface;
    kivi::desktop::Compositor &m_compositor;
    bool m_placed = false;
    bool m_top = false;
    double m_scale = 1.3;
};

// Becomes the only pill. The lock file names this process, so a new service can end it.
inline bool takePillLock(QLockFile &lock) {
    lock.setStaleLockTime(Kivi::kTimings.app.pillLockStale);
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < Kivi::kTimings.app.pillLock) {
        if (lock.tryLock(Kivi::kTimings.app.pillLockTry))
            break;
        QThread::msleep(Kivi::kTimings.app.pillLockPause);
    }
    return lock.isLocked();
}

class Theme;
std::unique_ptr<Theme> makePillTheme(const QString &directory, kivi::desktop::Compositor &compositor, QObject *parent);

// Watches the pill's capsule item and tells the surface when its geometry changes.
void followCapsule(QQuickWindow &window, kivi::desktop::PillSurface &surface);

int runPill(QGuiApplication &app);

} // namespace kivi::ui
