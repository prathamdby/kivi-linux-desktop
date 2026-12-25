#include "desktop/hotkeys/hold.h"

#include "core/timings.h"

namespace kivi::desktop {

HeldShortcut::HeldShortcut(HotkeyEvent::Action action, QObject *parent) : QObject(parent), m_action(action) {
    m_expire.setSingleShot(true);
    connect(&m_expire, &QTimer::timeout, this, [this] {
        if (m_hold == Hold::Repeating || m_hold == Hold::Ending)
            release();
    });
}

bool HeldShortcut::held() const {
    return m_hold != Hold::Up;
}

// A modifier released first leaves no deactivation, so only a press the desktop
// keeps repeating expires. A single press stays down. A press that only ends the
// hold also expires: its modifiers may come up first, and paste waits while held().
void HeldShortcut::press() {
    const int gap = Kivi::kTimings.desktop.shortcutLostRelease;
    const bool repeat = m_hold != Hold::Up && m_since.isValid() && m_since.elapsed() < gap;
    m_since.start();
    if (repeat) {
        if (m_hold != Hold::Ending)
            m_hold = Hold::Repeating;
        m_expire.start(gap);
        return;
    }
    m_expire.stop();
    if (m_hold == Hold::Down || m_hold == Hold::Repeating) {
        m_hold = Hold::Ending;
        m_expire.start(gap);
        emit reported(HotkeyEvent{m_action, false});
        return;
    }
    m_hold = Hold::Down;
    emit reported(HotkeyEvent{m_action, true});
}

void HeldShortcut::release() {
    m_expire.stop();
    const bool owed = m_hold == Hold::Down || m_hold == Hold::Repeating;
    m_hold = Hold::Up;
    if (owed)
        emit reported(HotkeyEvent{m_action, false});
}

} // namespace kivi::desktop
