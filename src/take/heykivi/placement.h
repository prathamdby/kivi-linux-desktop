#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/box.h"
#include "take/heykivi/exchange.h"
#include "take/heykivi/kept_conversation.h"
#include "take/heykivi/recent.h"
#include "take/heykivi/target.h"
#include "take/heykivi/undo.h"

#include <QObject>

#include <memory>

namespace kivi::take::heykivi {

struct Written;

// Where one answer goes: into the field, or kept in the box. A failed exchange
// is shown there too.
class Placement : public QObject {
    Q_OBJECT

public:
    Placement(DesktopPort &desktop, Recent &recent, KeptConversation &kept, BoxView &view, Undo &undo, Target &target,
              const Kivi::Timings &timings, QObject *parent);

    void drop();
    void fail(Failure failure);
    void apply(const Applied &applied);

signals:
    void stageRequested(bool writing);
    void hintRequested(const QString &hint);
    void changed();

private:
    void write(const Applied &applied, bool replacing);
    void written(const QString &turnId, const Written &written);
    void placed(const QString &turnId, Keep keep);
    void keep(const QString &turnId, Keep keep, const QString &banner = QString());

    DesktopPort &m_desktop;
    Recent &m_recent;
    KeptConversation &m_kept;
    BoxView &m_view;
    Undo &m_undo;
    Target &m_target;
    const Kivi::Timings &m_timings;
    std::unique_ptr<QObject> m_write;
};

} // namespace kivi::take::heykivi
