#pragma once

#include "core/types.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

namespace kivi::desktop {

class HeldShortcut : public QObject {
    Q_OBJECT
public:
    explicit HeldShortcut(HotkeyEvent::Action action, QObject *parent = nullptr);

    void press();
    void release();
    bool held() const;

signals:
    void reported(const HotkeyEvent &event);

private:
    QTimer m_expire;
    QElapsedTimer m_since;
    HotkeyEvent::Action m_action;
    enum class Hold { Up, Down, Repeating, Ending };
    Hold m_hold = Hold::Up;
};

} // namespace kivi::desktop
