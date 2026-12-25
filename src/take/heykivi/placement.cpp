#include "take/heykivi/placement.h"

#include "take/heykivi/answer_write.h"
#include "take/heykivi/controller.h"
#include "take/heykivi/rules.h"

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

Placement::Placement(DesktopPort &desktop, Recent &recent, KeptConversation &kept, BoxView &view, Undo &undo,
                     Target &target, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_recent(recent), m_kept(kept), m_view(view), m_undo(undo),
      m_target(target), m_timings(timings) {}

void Placement::drop() {
    m_write.reset();
}

void Placement::fail(Failure failure) {
    emit stageRequested(false);
    m_target.held.reset();
    if (m_kept.openQuestion() && failure != Failure::ConversationFull) {
        m_view.error = Controller::tr("Couldn’t send your answer. The question is still here.");
    } else {
        switch (failure) {
        case Failure::Network:
            m_view.error = Controller::tr("Connection lost. Check your internet and try again.");
            break;
        case Failure::Refused:
            m_view.error = Controller::tr("Couldn’t complete that request. Try again.");
            break;
        case Failure::TooSlow:
            m_view.error = Controller::tr("Kivi took too long. Try again.");
            break;
        case Failure::ConversationFull:
            m_view.error = Controller::tr("This conversation is full. Start a new one.");
            break;
        }
    }
    m_view.open = true;
    emit hintRequested({});
    emit changed();
}

void Placement::apply(const Applied &applied) {
    emit stageRequested(false);
    m_kept.take(applied);
    m_view.selected = -1;
    m_view.text.clear();
    m_view.error.clear();

    if (applied.kind == OutcomeKind::Author) {
        if (m_target.secure) {
            keep(applied.turnId, Keep::Password);
            return;
        }
        const bool replaces = applied.placement == "replace_target"_L1;
        if (m_target.refuseRewrite
            && (replaces || applied.regime == "edit"_L1 || applied.requested == "replace_target"_L1)) {
            keep(applied.turnId, *m_target.refuseRewrite);
            return;
        }
        if (applied.placement == "insert_at_caret"_L1) {
            write(applied, false);
            return;
        }
        if (replaces) {
            if (!m_target.window || !m_target.canReplace.value_or(false))
                keep(applied.turnId, Keep::Nowhere);
            else
                write(applied, true);
            return;
        }
    }
    if (applied.kind != OutcomeKind::Clarify)
        m_target.held.reset();
    m_kept.save();
    m_view.open = true;
    emit hintRequested(applied.kind == OutcomeKind::Clarify ? Controller::tr("tell kivi what you mean")
                                                            : Controller::tr("kept in kivi"));
    emit changed();
}

void Placement::write(const Applied &applied, bool replacing) {
    emit stageRequested(true);
    emit changed();
    auto job = std::make_unique<AnswerWrite>(m_desktop, m_recent, m_timings, m_target, applied.text, this);
    AnswerWrite *writing = job.get();
    m_write = std::move(job);
    const auto done = [this, turnId = applied.turnId](const Written &result) {
        const QString turn = turnId; // the job owns this callback
        const Written outcome = result;
        m_write.reset();
        written(turn, outcome);
    };
    if (replacing)
        writing->replace(done);
    else
        writing->insert(done);
}

void Placement::written(const QString &turnId, const Written &result) {
    if (result.kept) {
        keep(turnId, *result.kept, result.banner);
        return;
    }
    emit stageRequested(false);
    m_recent.dictations().forget(result.window->appId);
    if (result.verified) {
        m_kept.value().placed(turnId, u"verified"_s, {}, {});
        if (result.change)
            m_undo.propose(*result.change, turnId);
    } else {
        placed(turnId, Keep::Unconfirmed);
        m_view.open = true;
    }
    m_kept.save();
    emit hintRequested(result.verified ? Controller::tr("updated") : Controller::tr("kept in kivi"));
    emit changed();
}

void Placement::placed(const QString &turnId, Keep keep) {
    const QString app = m_target.window ? appName(m_target.window->appId) : QString();
    m_kept.value().placed(turnId, keptStatus(keep), keptReason(keep), notPastedLine(keep, app));
}

void Placement::keep(const QString &turnId, Keep keep, const QString &banner) {
    emit stageRequested(false);
    placed(turnId, keep);
    m_target.held.reset();
    m_kept.save();
    const QString line = banner.isEmpty() ? keptBanner(keep) : banner;
    if (!line.isEmpty())
        m_view.banner = line;
    m_view.open = true;
    emit hintRequested(line.isEmpty() ? Controller::tr("kept in kivi") : line);
    emit changed();
}

} // namespace kivi::take::heykivi
