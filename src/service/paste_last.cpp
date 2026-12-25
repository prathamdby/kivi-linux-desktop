#include "service/paste_last.h"

#include <QPointer>

namespace kivi::service {
namespace {

Message couldNotPaste() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Couldn’t paste here — focus an editable field and try again."), {}, {}};
}

bool hasWindow(const std::optional<FocusedWindow> &window) {
    return window.has_value() && (window->pid > 0 || !window->id.isEmpty());
}

} // namespace

PasteLast::PasteLast(store::TextRing &ring, DesktopPort &desktop, std::function<bool()> allowed, QObject *parent)
    : QObject(parent), m_ring(ring), m_desktop(desktop), m_allowed(std::move(allowed)) {}

void PasteLast::paste() {
    if (m_stage != Stage::Idle)
        return;
    if (m_allowed && !m_allowed())
        return;
    const QString text = m_ring.latest();
    if (text.isEmpty())
        return;
    m_stage = Stage::Looking;
    QPointer<PasteLast> self(this);
    m_desktop.focusedWindow(this, [self, text](const std::optional<FocusedWindow> &window) {
        if (self)
            self->focused(text, window);
    });
}

void PasteLast::focused(const QString &text, const std::optional<FocusedWindow> &window) {
    if (m_stage != Stage::Looking)
        return;
    if (m_allowed && !m_allowed()) {
        m_stage = Stage::Idle;
        return;
    }
    if (!hasWindow(window) || m_desktop.isKivi(*window)) {
        m_stage = Stage::Idle;
        return;
    }
    m_stage = Stage::Pasting;
    Delivery delivery;
    delivery.text = text;
    delivery.target = window;
    delivery.autoPaste = true;
    delivery.requireSameWindow = true;
    QPointer<PasteLast> self(this);
    m_desktop.deliver(delivery, [self](DeliveryResult result) {
        if (self)
            self->delivered(result);
    });
}

void PasteLast::delivered(const DeliveryResult &result) {
    m_stage = Stage::Idle;
    const Message next = result.ok ? Message{} : (result.error.isEmpty() ? couldNotPaste() : result.error);
    if (next.source == m_error.source && next.args == m_error.args && next.raw == m_error.raw)
        return;
    m_error = next;
    emit errorChanged();
}

} // namespace kivi::service
