#include "take/heykivi/dictation_watch.h"

#include "take/heykivi/controller.h"

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

DictationWatch::DictationWatch(TakePort &take, DesktopPort &desktop, Controller &controller, QObject *parent)
    : QObject(parent), m_take(take), m_desktop(desktop), m_controller(controller) {
    connect(&take, &TakePort::changed, this, &DictationWatch::read);
}

void DictationWatch::read() {
    const TakeSnapshot now = m_take.snapshot();
    const QString before = std::exchange(m_phase, now.phase);
    if (!now.phase.isEmpty() && now.phase != "idle"_L1) {
        if (!m_dictating && !now.retrying) {
            m_dictating = true;
            m_controller.dictationStarted();
        }
        if (m_dictating && now.phase == "finishing"_L1 && before != now.phase)
            m_controller.dictationHeard();
        return;
    }
    if (!std::exchange(m_dictating, false) || now.lastTakeStatus != "complete"_L1 || now.lastText.isEmpty())
        return;
    m_desktop.focusedWindow(this, [this, raw = now.lastRaw, pasted = now.lastText](
                                      const std::optional<FocusedWindow> &window) {
        if (window)
            m_controller.dictationDelivered(*window, raw, pasted);
    });
}

} // namespace kivi::take::heykivi
