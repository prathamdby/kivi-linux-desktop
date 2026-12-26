#pragma once

#include "core/ports.h"

#include <QObject>

#include <memory>

namespace kivi::desktop {

class X11Connection;

// Shortcuts Kivi grabs itself (X11, the GlobalShortcuts portal), or the lines
// to bind in a compositor that runs `kivi` instead.
class Hotkeys : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Whether a shortcut is held down right now.
    virtual bool held() const = 0;
    virtual DesktopStatus status() const = 0;
    virtual void requestAccess() {}

signals:
    void event(const HotkeyEvent &event);
    void statusChanged();
};

// `x11` is Kivi's X connection on an X11 session, otherwise null. Never null.
std::unique_ptr<Hotkeys> makeHotkeys(X11Connection *x11);

} // namespace kivi::desktop
