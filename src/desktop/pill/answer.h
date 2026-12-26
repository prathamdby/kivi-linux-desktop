#pragma once

#include <QPoint>

#include <memory>

class QScreen;
class QWindow;

namespace kivi::desktop {

// An overlay the caller positions. Showing it and clicking it leave focus where it was.
// The keyboard follows setKeyboard, and comes back to the previous window when that is false.
class AnswerSurface {
public:
    virtual ~AnswerSurface() = default;
    virtual bool attach(QWindow *window) = 0;
    virtual void moveTo(QScreen *screen, const QPoint &topLeft) = 0;
    virtual void setKeyboard(bool keyboard) = 0;
};

// Null when this desktop has no way to show the overlay.
std::unique_ptr<AnswerSurface> makeAnswerSurface();

} // namespace kivi::desktop
