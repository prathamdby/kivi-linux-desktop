#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace kivi::desktop {

// What the theme and the pill ask the compositor.
class Compositor : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // The connector name of the screen the person is working on, as QScreen
    // names it. Empty when this desktop does not say.
    virtual QString focusedOutput() = 0;
    // The corner radius the compositor gives windows, 0 when it gives none.
    virtual int cornerRadius() = 0;

signals:
    void focusedOutputChanged();
    void cornerRadiusChanged();
};

// The compositor of this session; never null.
std::unique_ptr<Compositor> makeCompositor();

} // namespace kivi::desktop
