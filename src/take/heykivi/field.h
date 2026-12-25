#pragma once

#include "core/ports.h"

#include <QList>
#include <QPointer>

#include <functional>
#include <optional>

namespace kivi::take::heykivi {

constexpr int kUndoFieldLimit = 40000;

bool sameWindow(const std::optional<FocusedWindow> &a, const std::optional<FocusedWindow> &b);
bool caretKnown(const FieldState &field);

// A selection Kivi made in somebody's field. The caret goes back where it was
// when this is restored or dropped, unless the selection has been typed over.
class HeldSelection {
    Q_DISABLE_COPY_MOVE(HeldSelection)

public:
    HeldSelection(DesktopPort &desktop, const std::optional<FocusedWindow> &window, const QString &fieldId, int caret,
                  QObject *context);
    ~HeldSelection() { restore(); }

    void restore();
    void keep() { m_caret.reset(); } // it is being typed over

private:
    DesktopPort &m_desktop;
    std::optional<FocusedWindow> m_window;
    QString m_fieldId;
    std::optional<int> m_caret;
    QPointer<QObject> m_context;
};

// Reads the field after each delay in turn until `matches` accepts it.
void readBack(DesktopPort &desktop, const QList<int> &delays, const FocusedWindow &window,
              std::function<bool(const FieldState &)> matches, QObject *context,
              std::function<void(bool, const FieldState &)> done);

} // namespace kivi::take::heykivi
