#include "take/heykivi/undo.h"

#include <QPointer>

namespace kivi::take::heykivi {

Undo::Undo(DesktopPort &desktop, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_timings(timings) {}

std::optional<QString> Undo::original() const {
    if (!m_change)
        return std::nullopt;
    return m_change->plan.original;
}

void Undo::propose(const Change &change, const QString &turnId) {
    drop();
    m_change = change;
    m_offer = {UndoOffer::Ready, turnId, appName(change.window->appId), {}};
}

void Undo::run(bool busy) {
    if (m_offer.state != UndoOffer::Ready || !m_change)
        return;
    if (busy) {
        finish(UndoOffer::LeftAlone, tr("Kivi is busy with another change. Try again in a moment."));
        return;
    }
    m_offer.state = UndoOffer::Working;
    m_attempt = std::make_unique<QObject>();
    findField();
}

void Undo::abandon() {
    if (!running())
        return;
    m_attempt.reset();
    m_selection.reset();
    m_offer.state = UndoOffer::LeftAlone;
    m_offer.reason = notConfirmed();
}

void Undo::drop() {
    m_attempt.reset();
    m_selection.reset();
    m_change.reset();
    m_offer = {};
}

void Undo::findField() {
    m_desktop.focusedWindow(m_attempt.get(), [this](const std::optional<FocusedWindow> &window) {
        if (!sameWindow(window, m_change->window)) {
            finish(UndoOffer::LeftAlone, notFound());
            return;
        }
        m_desktop.focusedField(window, m_attempt.get(), [this](const FieldState &field) { select(field); });
    });
}

void Undo::select(const FieldState &field) {
    if (field.secure || !field.answered || field.id != m_change->fieldId || !field.value) {
        finish(UndoOffer::LeftAlone, notFound());
        return;
    }
    if (*field.value != m_change->after) {
        finish(UndoOffer::LeftAlone, tr("The text in %1 changed since, so Kivi left it.").arg(m_offer.appName));
        return;
    }
    const UndoPlan &plan = m_change->plan;
    const int caret = field.caret >= 0 ? field.caret : plan.start + plan.length;
    m_selection = std::make_unique<HeldSelection>(m_desktop, m_change->window, field.id, caret, this);
    m_desktop.selectText(m_change->window, field.id, plan.start, plan.length, m_attempt.get(), [this](bool ok) {
        if (ok) {
            putBack();
            return;
        }
        m_selection->keep();
        finish(UndoOffer::LeftAlone, notFound());
    });
}

void Undo::putBack() {
    Delivery delivery;
    delivery.text = m_change->plan.original;
    delivery.target = m_change->window;
    delivery.requireSameWindow = true;
    delivery.replaces = Replaced{m_change->fieldId, m_change->after.mid(m_change->plan.start, m_change->plan.length)};
    m_selection->keep(); // moving the caret now would race the paste
    m_desktop.deliver(delivery,
                      [this, attempt = QPointer<QObject>(m_attempt.get())](const DeliveryResult &result) {
                          if (!attempt)
                              return;
                          if (!result.ok) {
                              finish(UndoOffer::LeftAlone, notConfirmed());
                              return;
                          }
                          const auto &delays = m_timings.heyKivi.undoReadBack;
                          readBack(
                              m_desktop, {std::begin(delays), std::end(delays)}, *m_change->window,
                              [before = m_change->before, id = m_change->fieldId](const FieldState &field) {
                                  return field.id == id && field.value == before;
                              },
                              attempt,
                              [this](bool restored, const FieldState &) {
                                  if (restored)
                                      finish(UndoOffer::PutBack);
                                  else
                                      finish(UndoOffer::LeftAlone, notConfirmed());
                              });
                      });
}

void Undo::finish(UndoOffer::State state, const QString &reason) {
    m_selection.reset();
    m_offer.state = state;
    m_offer.reason = reason;
    emit settled();
}

QString Undo::notFound() const {
    return tr("Kivi couldn’t find that text in %1 any more, so it left it.").arg(m_offer.appName);
}

QString Undo::notConfirmed() const {
    return tr("Kivi couldn’t confirm your text went back into %1.").arg(m_offer.appName);
}

} // namespace kivi::take::heykivi
