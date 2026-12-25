#include "take/heykivi/controller.h"

#include "take/heykivi/answer_write.h"
#include "take/heykivi/target_search.h"

#include <QPointer>

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

namespace {

constexpr int kAnswerLimit = 20000;

} // namespace

Controller::Controller(DesktopPort &desktop, AccountPort &account, const QString &storePath,
                       const QByteArray &storeKey, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_account(account), m_timings(timings), m_recent(desktop),
      m_kept(account, storePath, storeKey), m_undo(desktop, m_timings, this) {
    m_editHint.setSingleShot(true);
    connect(&m_editHint, &QTimer::timeout, this, [this] {
        if (m_stage == Stage::Listening)
            setHint(tr("say your edit, then tap"));
    });
    m_boxLinger.setSingleShot(true);
    connect(&m_boxLinger, &QTimer::timeout, this, [this] {
        if (m_view.hovered)
            m_boxLinger.start(m_timings.heyKivi.undoLinger);
        else
            closeBox();
    });
    connect(&m_undo, &Undo::settled, this, [this] {
        if (m_view.open)
            m_boxLinger.start(m_timings.heyKivi.undoLinger);
        emit changed();
    });
}

Controller::~Controller() = default;

void Controller::setAnswerKey(const QString &key) {
    m_answerKey = key;
    emit changed();
}

void Controller::keyDown() {
    if (m_stage == Stage::Writing || m_stage == Stage::Requesting || m_stage == Stage::Transcribing
        || m_undo.running())
        return;
    if (isListening()) {
        finishListening();
        return;
    }
    startListening();
    if (m_kept.openQuestion()) {
        setHint(tr("answer kivi"));
        retarget([] {});
    } else {
        search(false, [this](Target target) { targetResolved(std::move(target)); });
    }
}

void Controller::keyUp() {
    if (m_stage != Stage::Listening)
        return;
    if (m_press.elapsed() >= m_timings.heyKivi.holdToSubmit) {
        finishListening();
        return;
    }
    m_stage = Stage::Latched;
    setHint(tr("listening — tap again to finish"));
}

void Controller::startListening() {
    m_search.reset();
    m_editHint.stop();
    m_stage = Stage::Listening;
    m_press.start();
    m_waiting.reset();
    m_undo.drop();
    m_boxLinger.stop();
    m_view.error.clear();
    m_view.banner.clear();
    emit listenRequested();
    emit changed();
}

void Controller::finishListening() {
    m_stage = Stage::Transcribing;
    emit listenFinished();
    emit changed();
}

void Controller::search(bool answering, std::function<void(Target)> done) {
    const Turn *turn = m_view.text.isEmpty() ? m_view.selectedTurn(m_kept.value()) : nullptr;
    const ShownText shown{m_view.shownText(m_kept.value()), turn ? turn->turnId : QString()};
    m_search = std::make_unique<TargetSearch>(m_desktop, m_recent, m_timings,
                                              SearchOptions{answering, m_screenContext, shown}, this);
    m_search->run([this, done](Target target) {
        m_search.reset();
        done(std::move(target));
    });
}

void Controller::retarget(std::function<void()> then) {
    const Turn *pending = m_kept.value().pendingTurn();
    const bool asksTarget = pending && !pending->clarifications.isEmpty()
                            && pending->clarifications.constLast().waitingFor == "target"_L1;
    if (!asksTarget) {
        then();
        return;
    }
    search(true, [this, then](Target target) {
        if (target.kind == TargetKind::Selection) {
            if (m_target.held)
                m_target.held->keep(); // the user has since selected something else
            m_view.banner = target.warning;
            m_target = std::move(target);
        }
        if (m_waiting)
            send(*std::exchange(m_waiting, std::nullopt));
        else
            then();
    });
}

void Controller::targetResolved(Target target) {
    m_target = std::move(target);
    if (!m_target.warning.isEmpty())
        m_view.banner = m_target.warning;
    if (m_waiting) {
        send(*std::exchange(m_waiting, std::nullopt));
        return;
    }
    setHint(m_target.label);
    m_editHint.start(m_timings.heyKivi.editHint);
}

void Controller::instruction(const QString &text) {
    if (!isListening() && m_stage != Stage::Transcribing)
        return;
    if (text.trimmed().isEmpty()) {
        cancel();
        return;
    }
    m_stage = Stage::Transcribing;
    if (m_search)
        m_waiting = Instruction{text, Input::Voice};
    else
        send({text, Input::Voice});
}

void Controller::cancel() {
    if (!isBusy())
        return;
    if (isListening() || m_stage == Stage::Transcribing)
        emit listenDiscarded();
    m_search.reset();
    m_job.reset();
    m_target.held.reset();
    m_editHint.stop();
    m_stage = Stage::Idle;
    m_undo.abandon();
    m_waiting.reset();
    setHint({});
    emit changed();
}

void Controller::send(const Instruction &instruction) {
    m_stage = Stage::Requesting;
    setHint({});
    emit changed();
    auto exchange = std::make_unique<Exchange>(m_desktop, m_account, m_timings, m_target, this);
    Exchange *sending = exchange.get();
    m_job = std::move(exchange);
    sending->send(instruction, m_kept.isClosed() ? Conversation() : m_kept.value(), m_screenContext,
                  [this](Answered result) {
                      m_job.reset();
                      answered(std::move(result));
                  });
}

void Controller::answered(Answered result) {
    m_target = std::move(result.target);
    if (result.failure)
        fail(*result.failure);
    else
        apply(*result.applied);
}

void Controller::fail(Failure failure) {
    m_stage = Stage::Idle;
    m_target.held.reset();
    if (m_kept.openQuestion() && failure != Failure::ConversationFull) {
        m_view.error = tr("Couldn’t send your answer. The question is still here.");
    } else {
        switch (failure) {
        case Failure::Network:
            m_view.error = tr("Connection lost. Check your internet and try again.");
            break;
        case Failure::Refused:
            m_view.error = tr("Couldn’t complete that request. Try again.");
            break;
        case Failure::TooSlow:
            m_view.error = tr("Kivi took too long. Try again.");
            break;
        case Failure::ConversationFull:
            m_view.error = tr("This conversation is full. Start a new one.");
            break;
        }
    }
    m_view.open = true;
    setHint({});
    emit changed();
}

void Controller::apply(const Applied &applied) {
    m_stage = Stage::Idle;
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
    setHint(applied.kind == OutcomeKind::Clarify ? tr("tell kivi what you mean") : tr("kept in kivi"));
    emit changed();
}

void Controller::write(const Applied &applied, bool replacing) {
    m_stage = Stage::Writing;
    emit changed();
    auto job = std::make_unique<AnswerWrite>(m_desktop, m_recent, m_timings, m_target, applied.text, this);
    AnswerWrite *writing = job.get();
    m_job = std::move(job);
    const auto done = [this, turnId = applied.turnId](const Written &result) {
        const QString turn = turnId; // the job owns this callback
        const Written outcome = result;
        m_job.reset();
        written(turn, outcome);
    };
    if (replacing)
        writing->replace(done);
    else
        writing->insert(done);
}

void Controller::written(const QString &turnId, const Written &result) {
    if (result.kept) {
        keep(turnId, *result.kept, result.banner);
        return;
    }
    m_stage = Stage::Idle;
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
    setHint(result.verified ? tr("updated") : tr("kept in kivi"));
    emit changed();
}

void Controller::placed(const QString &turnId, Keep keep) {
    const QString app = m_target.window ? appName(m_target.window->appId) : QString();
    m_kept.value().placed(turnId, keptStatus(keep), keptReason(keep), notPastedLine(keep, app));
}

void Controller::keep(const QString &turnId, Keep keep, const QString &banner) {
    m_stage = Stage::Idle;
    placed(turnId, keep);
    m_target.held.reset();
    m_kept.save();
    const QString line = banner.isEmpty() ? keptBanner(keep) : banner;
    if (!line.isEmpty())
        m_view.banner = line;
    m_view.open = true;
    setHint(line.isEmpty() ? tr("kept in kivi") : line);
    emit changed();
}

void Controller::undo() {
    m_undo.run(m_stage != Stage::Idle);
    if (m_undo.running())
        emit changed();
}

void Controller::copyOriginal() {
    if (const auto original = m_undo.original())
        copy(*original);
}

void Controller::copy(const QString &text) {
    m_desktop.copy(text, [self = QPointer<Controller>(this)](bool ok) {
        if (!self || ok)
            return;
        self->m_view.banner = tr("Couldn't copy. Try again.");
        emit self->changed();
    });
}

void Controller::restore() {
    if (m_kept.restore())
        emit changed();
}

void Controller::forget() {
    cancel();
    m_recent.clear();
    m_kept.clear();
    m_target = {};
    m_undo.drop();
    closeBox();
}

void Controller::dictationStarted() {
    if (m_undo.offer().state == UndoOffer::None || m_undo.running())
        return;
    m_undo.drop();
    m_boxLinger.stop();
    emit changed();
}

void Controller::dictationHeard() {
    if (m_stage != Stage::Idle && m_stage != Stage::Writing)
        return;
    m_recent.dictations().retireOpenings();
    m_undo.drop();
    if (m_kept.value().isEmpty() && m_view.text.isEmpty()) {
        emit changed();
        return;
    }
    m_kept.clear();
    m_target = {};
    closeBox();
}

void Controller::dictationDelivered(const FocusedWindow &window, const QString &raw, const QString &pasted) {
    m_undo.drop();
    m_recent.dictated(window, raw, pasted);
}

void Controller::openBox() {
    m_view.open = true;
    emit changed();
}

void Controller::closeBox() {
    m_view.close();
    m_boxLinger.stop();
    emit changed();
}

void Controller::showKeptText(const QString &text, const QString &banner) {
    m_view.text = text;
    m_view.banner = banner;
    m_view.error.clear();
    m_view.open = true;
    emit changed();
}

void Controller::toggleExpanded() {
    m_view.expanded = !m_view.expanded;
    emit changed();
}

void Controller::selectEvent(int event) {
    if (event < 0 || event >= eventCount(m_kept.value()))
        return;
    m_view.selected = event;
    emit changed();
}

void Controller::followUp() {
    if (isBusy())
        return;
    if (m_kept.openQuestion()) {
        keyDown();
    } else {
        Target target;
        target.label = tr("ask kivi");
        target.text = m_view.shownText(m_kept.value());
        const Turn *turn = m_view.text.isEmpty() ? m_view.selectedTurn(m_kept.value()) : nullptr;
        if (turn && turn->kind == OutcomeKind::Author)
            target.revisesTurnId = turn->turnId;
        startListening();
        targetResolved(std::move(target));
    }
    m_stage = Stage::Latched;
}

void Controller::answer(const QString &text) {
    const QString reply = text.left(kAnswerLimit);
    if (!m_kept.openQuestion() || isBusy() || reply.trimmed().isEmpty())
        return;
    m_search.reset();
    m_view.error.clear();
    m_stage = Stage::Transcribing;
    emit changed();
    retarget([this, reply] { send({reply, Input::Typed}); });
}

void Controller::editText(const QString &text) {
    if (!m_view.text.isEmpty()) {
        m_view.text = text;
    } else {
        const Turn *turn = m_view.selectedTurn(m_kept.value());
        if (!turn || turn->kind != OutcomeKind::Author)
            return;
        for (Turn &stored : m_kept.value().turns) {
            if (stored.turnId == turn->turnId)
                stored.text = text;
        }
        m_kept.save();
    }
    emit changed();
}

void Controller::askToEdit(const QString &instruction) {
    const QString text = m_view.shownText(m_kept.value());
    if (isBusy() || text.isEmpty() || instruction.trimmed().isEmpty())
        return;
    m_stage = Stage::Requesting;
    emit changed();
    auto call = std::make_unique<TextEditCall>(m_account, m_timings, this);
    TextEditCall *editing = call.get();
    m_job = std::move(call);
    editing->send(text, instruction, [this](std::optional<QString> edited) {
        m_job.reset();
        m_stage = Stage::Idle;
        if (edited)
            editText(*edited);
        else
            m_view.banner = tr("edit failed — try again");
        emit changed();
    });
}

QVariantMap Controller::box() const {
    BoxStatus status;
    status.busy = m_stage != Stage::Idle && m_stage != Stage::Writing;
    status.requesting = m_stage == Stage::Requesting;
    status.writing = m_stage == Stage::Writing || m_undo.running();
    status.restored = m_kept.isRestored();
    status.answerKey = m_answerKey;
    status.undo = m_undo.offer();
    return boxMap(m_view, m_kept.value(), status);
}

void Controller::setHint(const QString &hint) {
    if (m_hint == hint)
        return;
    m_hint = hint;
    emit hintChanged();
}

} // namespace kivi::take::heykivi
