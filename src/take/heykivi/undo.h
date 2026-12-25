#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/field.h"
#include "take/heykivi/presentation.h"
#include "take/heykivi/rules.h"

#include <QObject>

#include <memory>
#include <optional>

namespace kivi::take::heykivi {

// A rewrite that can still be taken back.
struct Change {
    std::optional<FocusedWindow> window;
    QString fieldId, before, after;
    UndoPlan plan;
};

// The one offer to undo, and the putting back when it is taken up.
class Undo : public QObject {
    Q_OBJECT

public:
    Undo(DesktopPort &desktop, const Kivi::Timings &timings, QObject *parent);

    const UndoOffer &offer() const { return m_offer; }
    bool running() const { return m_offer.state == UndoOffer::Working; }
    std::optional<QString> original() const;

    void propose(const Change &change, const QString &turnId);
    void run(bool busy);
    void abandon(); // gives up on a running one and offers the original instead
    void drop();

signals:
    void settled();

private:
    void findField();
    void select(const FieldState &field);
    void putBack();
    void finish(UndoOffer::State state, const QString &reason = QString());
    QString notFound() const;
    QString notConfirmed() const;

    DesktopPort &m_desktop;
    const Kivi::Timings &m_timings;
    std::optional<Change> m_change;
    UndoOffer m_offer;
    std::unique_ptr<QObject> m_attempt;
    std::unique_ptr<HeldSelection> m_selection;
};

} // namespace kivi::take::heykivi
