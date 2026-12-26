#include "ui/models/recentkeys.h"

#include <Qt>

namespace kivi::ui {
namespace {

RecentKeyDecision selecting(const QString &id) {
    return {true, true, id, false, false};
}

} // namespace

RecentKeyDecision RecentKeys::decide(int key, int modifiers, const QStringList &shownIds, const QString &selectedId,
                                     bool selectedHasCopy) {
    Qt::KeyboardModifiers held(modifiers);
    held.setFlag(Qt::KeypadModifier, false);
    const qsizetype index = selectedId.isEmpty() ? -1 : shownIds.indexOf(selectedId);
    const bool canMove = !shownIds.isEmpty() && !held.testFlag(Qt::ControlModifier);
    const bool canCopy = index >= 0 && selectedHasCopy;
    RecentKeyDecision decision{false, false, selectedId, false, false};
    switch (key) {
    case Qt::Key_Down:
        return canMove ? selecting(shownIds.at(qMin(shownIds.size() - 1, index + 1))) : decision;
    case Qt::Key_Up:
        return canMove ? selecting(shownIds.at(qMax(qsizetype(0), index - 1))) : decision;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        decision.copy = decision.handled = held == Qt::NoModifier && canCopy;
        break;
    case Qt::Key_C:
        decision.copy = decision.handled = held == Qt::ControlModifier && canCopy;
        break;
    case Qt::Key_Space:
        decision.open = decision.handled = held == Qt::NoModifier && index >= 0;
        break;
    case Qt::Key_Escape:
        return selectedId.isEmpty() ? decision : selecting({});
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        // Not handled, so that focus still moves on.
        if (!selectedId.isEmpty()) {
            decision = selecting({});
            decision.handled = false;
        }
        break;
    default:
        break;
    }
    return decision;
}

} // namespace kivi::ui
