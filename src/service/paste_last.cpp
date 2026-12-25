#include "service/paste_last.h"

#include <QPointer>

namespace kivi::service {

PasteLast::PasteLast(store::TextRing &ring, const SettingsStore &settings, DesktopPort &desktop, QObject *parent)
    : QObject(parent), m_ring(ring), m_settings(settings), m_desktop(desktop) {
    m_desktop.watchHotkeys(this, [this](const HotkeyEvent &event) { onHotkey(event); });
}

void PasteLast::onHotkey(const HotkeyEvent &event) {
    if (event.action == HotkeyEvent::PasteLast && event.pressed)
        paste();
}

void PasteLast::paste() {
    if (m_stage != Stage::Idle || m_settings.current().pasteLastChord.isEmpty())
        return;
    const QString text = m_ring.latest();
    if (text.isEmpty())
        return;
    m_stage = Stage::Pasting;
    Delivery delivery;
    delivery.text = text;
    delivery.autoPaste = m_settings.current().autoPaste;
    QPointer<PasteLast> self(this);
    m_desktop.deliver(delivery, [self](DeliveryResult) {
        if (self)
            self->m_stage = Stage::Idle;
    });
}

} // namespace kivi::service
