#include "take/heykivi/field.h"

#include <QTimer>

#include <utility>

namespace kivi::take::heykivi {

bool sameWindow(const std::optional<FocusedWindow> &a, const std::optional<FocusedWindow> &b) {
    return a && b && a->appId == b->appId && a->id == b->id && a->pid == b->pid;
}

bool caretKnown(const FieldState &field) {
    return field.answered && field.editable && field.caret >= 0 && field.selection.isEmpty();
}

HeldSelection::HeldSelection(DesktopPort &desktop, const std::optional<FocusedWindow> &window, const QString &fieldId,
                             int caret, QObject *context)
    : m_desktop(desktop), m_window(window), m_fieldId(fieldId), m_context(context) {
    if (caret >= 0)
        m_caret = caret;
}

void HeldSelection::restore() {
    if (const auto caret = std::exchange(m_caret, std::nullopt); caret && m_context)
        m_desktop.selectText(m_window, m_fieldId, *caret, 0, m_context, [](bool) {});
}

void readBack(DesktopPort &desktop, const QList<int> &delays, const FocusedWindow &window,
              std::function<bool(const FieldState &)> matches, QObject *context,
              std::function<void(bool, const FieldState &)> done) {
    QTimer::singleShot(delays.value(0), context, [&desktop, delays, window, matches, context, done] {
        desktop.focusedField(window, context,
                             [&desktop, delays, window, matches, context, done](const FieldState &field) {
                                 if (matches(field))
                                     done(true, field);
                                 else if (delays.size() > 1)
                                     readBack(desktop, delays.mid(1), window, matches, context, done);
                                 else
                                     done(false, field);
                             });
    });
}

} // namespace kivi::take::heykivi
