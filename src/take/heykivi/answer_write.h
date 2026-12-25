#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/recent.h"
#include "take/heykivi/target.h"
#include "take/heykivi/undo.h"

#include <QObject>

#include <functional>
#include <optional>

namespace kivi::take::heykivi {

struct Written {
    std::optional<Keep> kept; // set when the answer stays in Kivi
    QString banner;
    std::optional<FocusedWindow> window; // where it was typed
    bool verified = false;               // and seen there
    std::optional<Change> change;        // what can be undone
};

// Types one answer into the window it was meant for, or says why not.
// Destroying it stops anything not yet typed.
class AnswerWrite : public QObject {
    Q_OBJECT

public:
    AnswerWrite(DesktopPort &desktop, Recent &recent, const Kivi::Timings &timings, const Target &target,
                const QString &answer, QObject *parent);

    void replace(std::function<void(Written)> done); // over the text the instruction was about
    void insert(std::function<void(Written)> done);  // at the caret

private:
    void replaceIn(const FocusedWindow &window, const FieldState &field);
    void insertIn(const FocusedWindow &window, const FieldState &field);
    void deliver(const FocusedWindow &window, const QString &text, const std::optional<QString> &before,
                 bool replacing, bool selected); // `selected`: the field itself reports the text being replaced
    void keep(Keep why, const QString &banner = QString());
    void finish(Written written);

    DesktopPort &m_desktop;
    Recent &m_recent;
    const Kivi::Timings &m_timings;
    Target m_target;
    QString m_answer;
    std::function<void(Written)> m_done;
};

} // namespace kivi::take::heykivi
