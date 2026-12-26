#pragma once

#include <QMargins>
#include <QPoint>
#include <QRect>
#include <QRegion>
#include <QSize>

#include <memory>

class QScreen;
class QWindow;

namespace kivi::desktop {

// Keeps the pill above other windows without taking focus. Clicks pass through
// except where setInputRegion says otherwise.
class PillSurface {
public:
    virtual ~PillSurface() = default;
    // Called once, before the window is first shown.
    virtual bool attach(QWindow *window) = 0;
    // Puts the window on `screen`, at the top or bottom edge. The left margin
    // centres it; the other one is its distance from that edge.
    virtual void place(QScreen *screen, bool top, const QSize &size, const QMargins &margins) = 0;
    // `topLeft` is in screen-local logical pixels. A later place() returns to the edge.
    virtual void moveTo(QScreen *screen, const QPoint &topLeft) = 0;
    // Window coordinates. Empty means every click passes through.
    virtual void setInputRegion(const QRegion &region) = 0;
    // Drawn capsule in window coordinates. X11 clips to it when no compositor
    // is blending the edges. `shown` is false once opacity has reached 0, so
    // clear pixels do not leave a black capsule. Other desktops ignore it.
    virtual void setCapsule(const QRect &, int, bool = true) {}
};

// Null when this desktop has no way to show the pill.
std::unique_ptr<PillSurface> makePillSurface();

// Call before constructing the pill's QGuiApplication: picks the Qt platform
// whose windows can do what the pill needs.
void preparePillPlatform();

} // namespace kivi::desktop
