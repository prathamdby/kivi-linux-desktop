#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/recent.h"
#include "take/heykivi/target.h"

#include <QObject>

#include <functional>
#include <memory>

namespace kivi::take::heykivi {

// The answer box's own text, which an instruction is about when nothing outside
// is.
struct ShownText {
    QString text, turnId;
};

struct SearchOptions {
    bool answering = false; // the user is answering which text they meant
    bool screenContext = false;
    ShownText shown;
};

// Looks once for the text an instruction is about. Destroying it gives up and
// puts back whatever it had selected.
class TargetSearch : public QObject {
    Q_OBJECT

public:
    TargetSearch(DesktopPort &desktop, Recent &recent, const Kivi::Timings &timings, SearchOptions options,
                 QObject *parent);

    void run(std::function<void(Target)> done);

private:
    void inspect(const Target &target);
    void take(Target target, const FieldState &field);
    void probeCopy(const Target &target, const FieldState &field, bool retry);
    void takeSelection(Target target, const FieldState &field, const QString &selection, bool fromCopy);
    void tryLastDictation(Target target, const FieldState &field);
    void selectDictation(const Target &rewrite, const FieldState &field, int at, int length);
    void refuse(Target target, const FieldState &field, Keep keep);
    void writingHere(Target target, const FieldState &field);
    void finish(Target target, const FieldState &field);

    DesktopPort &m_desktop;
    Recent &m_recent;
    const Kivi::Timings &m_timings;
    SearchOptions m_options;
    std::function<void(Target)> m_done;
    std::shared_ptr<HeldSelection> m_selection;
};

} // namespace kivi::take::heykivi
