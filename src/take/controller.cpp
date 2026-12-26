#include "take/controller.h"

#include "store/clipboard.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/settings_store.h"
#include "take/wire.h"

#include <QPointer>

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

Message signInFirst(TakeCommand command) {
    switch (command) {
    case TakeCommand::Retry:
        return {QT_TRANSLATE_NOOP("Kivi", "Sign in to retry a failed dictation.")};
    case TakeCommand::RetryAll:
        return {QT_TRANSLATE_NOOP("Kivi", "Sign in to retry failed dictations.")};
    default:
        return {QT_TRANSLATE_NOOP("Kivi", "Sign in with your Sarvam account first.")};
    }
}

} // namespace

Controller::Controller(Services services, QObject *parent)
    : TakePort(parent), m_services(std::move(services)),
      m_retrySources(m_services.history, m_services.recordings, m_services.account), m_phase(phase()) {}

Controller::~Controller() {
    leaveSlot(u"shutdown"_s);
}

// Commands

void Controller::command(TakeCommand command, const QString &takeId, Reply reply) {
    const PendingCommand pending{command, takeId, std::move(reply)};
    if (m_preparing)
        m_waiting.enqueue(pending);
    else
        run(pending);
}

void Controller::run(const PendingCommand &pending) {
    const Reply &reply = pending.reply;
    switch (answerTo(pending.command, m_take ? std::optional(m_take->slot()) : std::nullopt)) {
    case Answer::Ignore:
        break;
    case Answer::ClearError:
        m_services.notices.clearError();
        publish();
        break;
    case Answer::PlayStartCue:
        m_services.playCue(CuePlayer::Cue::Start);
        break;
    case Answer::StartDictation:
        if (!m_services.account.scope()) {
            refuse(reply, signInFirst(pending.command));
            return;
        }
        beginNew(newSpec(Kind::Dictation), u"new_dictation"_s);
        break;
    case Answer::ReadSelection:
        if (!m_services.account.scope()) {
            refuse(reply, signInFirst(pending.command));
            return;
        }
        readSelection(reply); // answers later
        return;
    case Answer::EndSpeech:
        m_take->endSpeech();
        break;
    case Answer::Discard:
        if (!isRetry(m_take->spec().kind) && m_take->slot().stage == Stage::Authorizing)
            m_last.takeId.clear(); // it never reached the service
        leaveSlot(u"user"_s);
        m_services.notices.clearError();
        publish();
        startNextRetry();
        break;
    case Answer::RefuseBusy:
        refuse(reply, {QT_TRANSLATE_NOOP("Kivi", "finish dictating first")});
        return;
    case Answer::QueueRetry:
        queueRetry(pending.takeId, reply);
        return;
    case Answer::QueueAllRetries:
        queueAllRetries(reply);
        return;
    }
    reply(true, {}, {});
}

void Controller::refuse(const Reply &reply, const Message &why) {
    m_services.notices.error(why);
    publish();
    reply(false, {}, why);
}

void Controller::readSelection(const Reply &reply) {
    m_preparing.emplace(EditRequest{reply});
    m_services.desktop.focusedWindow(
        m_preparing->waiting.get(), [this](const std::optional<FocusedWindow> &window) {
            m_services.desktop.selection(window, m_preparing->waiting.get(), [this, window](const Selection &selection) {
                onSelection(window, selection);
            });
        });
}

void Controller::onSelection(const std::optional<FocusedWindow> &window, const Selection &selection) {
    const EditRequest request = std::move(*m_preparing);
    m_preparing.reset();
    if (selection.sensitive) {
        refuse(request.reply, {QT_TRANSLATE_NOOP("Kivi", "Kivi doesn't edit passwords or sensitive fields.")});
    } else if (selection.text.trimmed().isEmpty()) {
        refuse(request.reply, {QT_TRANSLATE_NOOP("Kivi", "Select the text you want to edit first.")});
    } else {
        Spec spec = newSpec(Kind::Edit);
        spec.editTarget = window;
        spec.selection = selection.text;
        beginNew(std::move(spec), u"new_edit"_s);
        request.reply(true, {}, {});
    }
    while (!m_preparing && !m_waiting.isEmpty())
        run(m_waiting.dequeue());
}

// Retries

void Controller::queueRetry(const QString &takeId, const Reply &reply) {
    if (!m_services.account.scope()) {
        reply(false, {}, signInFirst(TakeCommand::Retry));
        return;
    }
    if (takeId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "There is nothing to retry.")});
        return;
    }
    const bool running = m_take && isRetry(m_take->spec().kind) && m_take->id() == takeId;
    if (!running && !m_retryQueue.contains(takeId)) {
        Message whyNot;
        if (!m_retrySources.load(takeId, &whyNot)) {
            reply(false, {}, whyNot);
            return;
        }
        addRetries({takeId});
    }
    reply(true, {}, {});
}

void Controller::queueAllRetries(const Reply &reply) {
    if (!m_services.account.scope()) {
        reply(false, {}, signInFirst(TakeCommand::RetryAll));
        return;
    }
    QStringList takes = m_retrySources.all();
    takes.removeIf([this](const QString &id) {
        return m_retryQueue.contains(id) || (m_take && m_take->id() == id);
    });
    if (takes.isEmpty() && !retrying()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "There are no failed dictations to retry.")});
        return;
    }
    addRetries(takes);
    reply(true, {}, {});
}

void Controller::addRetries(const QStringList &takes) {
    if (!m_take)
        clearNotices();
    m_retryQueue.append(takes);
    publish();
    startNextRetry();
}

void Controller::startNextRetry() {
    while (!m_take && !m_retryQueue.isEmpty()) {
        const QString takeId = m_retryQueue.takeFirst();
        Message whyNot;
        std::optional<RetrySource> source = m_retrySources.load(takeId, &whyNot);
        if (source) {
            Spec spec = newSpec(source->pcm.isEmpty() ? Kind::TextRetry : Kind::RecordingRetry);
            spec.retry = std::move(*source);
            begin(std::move(spec));
        } else {
            m_services.notices.error(whyNot);
            publish();
        }
    }
}

bool Controller::retrying() const {
    return !m_retryQueue.isEmpty() || (m_take && isRetry(m_take->spec().kind));
}

void Controller::stopRunningRetry(const QString &reason) {
    if (m_take && isRetry(m_take->spec().kind))
        leaveSlot(reason);
}

void Controller::stopRetries(const QString &reason) {
    m_retryQueue.clear();
    stopRunningRetry(reason);
}

QSet<QString> Controller::retryableTakes() const {
    const QStringList takes = m_retrySources.all();
    return {takes.begin(), takes.end()};
}

// The slot

Spec Controller::newSpec(Kind kind) const {
    Spec spec;
    spec.kind = kind;
    spec.scope = *m_services.account.scope();
    spec.settings = m_services.settings.current();
    return spec;
}

void Controller::beginNew(Spec spec, const QString &reason) {
    stopRetries(reason);
    m_last.takeId.clear();
    m_last.status.clear();
    m_last.retryable = false;
    clearNotices();
    begin(std::move(spec));
}

void Controller::begin(Spec spec) {
    const bool fresh = !isRetry(spec.kind);
    m_take = std::make_unique<Take>(std::move(spec), Take::Services{m_services.account, m_services.desktop,
                                                                    m_services.settings, m_services.timings,
                                                                    m_services.makeSession});
    connect(m_take.get(), &Take::stageChanged, this, &Controller::onStageChanged);
    connect(m_take.get(), &Take::partial, this, &Controller::changed);
    connect(m_take.get(), &Take::level, this, &Controller::level);
    connect(m_take.get(), &Take::finished, this, &Controller::onFinished);
    publish();
    if (fresh) {
        m_last.takeId = m_take->id(); // for the reply; the window hears of it with the next change
        m_services.playCue(CuePlayer::Cue::Start);
    }
    m_take->start();
}

void Controller::onStageChanged() {
    m_last.takeId = m_take->id();
    if (phase() == m_phase)
        return;
    publish();
    if (m_take->slot().stage == Stage::Finishing && !isRetry(m_take->spec().kind))
        m_services.playCue(CuePlayer::Cue::Stop);
}

void Controller::leaveSlot(const QString &reason) {
    if (Take *take = m_take.release()) {
        take->disconnect(this);
        take->close(reason);
        take->deleteLater();
    }
}

void Controller::onFinished(const Outcome &outcome) {
    const Spec spec = m_take->spec();
    const bool retried = isRetry(spec.kind);
    leaveSlot(QString());

    const QString &takeId = outcome.record.id;
    if (outcome.saveRecord)
        m_services.history.add(outcome.record);
    if (retried && outcome.status == "complete"_L1)
        m_services.recordings.remove(takeId);
    if (!outcome.recording.isEmpty() && m_services.settings.current().retainFailedTakeAudio)
        m_services.recordings.save(
            takeId, spec.scope.userId, outcome.recording, kSampleRate, 1,
            recordingMeta(outcome.record, outcome.failureCode.isEmpty() ? u"unsafe_final"_s : outcome.failureCode));

    m_last.takeId = takeId;
    m_last.status = outcome.status;
    m_last.scope = spec.scope;
    m_last.retryable = !takeId.isEmpty() && m_services.recordings.contains(takeId);
    m_last.warning = outcome.warning.english();
    if (outcome.hasText) {
        m_last.text = outcome.text;
        m_last.raw = outcome.raw;
        m_last.at = outcome.record.createdAt;
        if (m_last.retryable)
            m_last.warning += u' ' + Message{QT_TRANSLATE_NOOP("Kivi", "Click Retry to finish.")}.english();
    }
    if (outcome.error.isEmpty())
        m_services.notices.clearError();
    else
        m_services.notices.error(outcome.error);
    publish();
    if (outcome.saveRecord)
        emit historyChanged();

    if (outcome.hasText && !retried)
        m_services.playCue(CuePlayer::Cue::Complete);
    if (outcome.reachedService)
        m_services.account.usageChanged();
    if (outcome.failureCode == "UNAUTHORIZED"_L1 && !retried)
        m_services.account.refreshBearer(this, [](bool, const QString &, const QString &) {});
    if (outcome.delivery)
        deliver(*outcome.delivery, outcome, spec);

    if (retried && !m_retryQueue.isEmpty())
        clearNotices();
    startNextRetry();
}

void Controller::deliver(const Delivery &delivery, const Outcome &outcome, const Spec &spec) {
    const auto done = [this, delivery, takeId = outcome.record.id, spec](const DeliveryResult &result) {
        const std::optional<AccountScope> now = m_services.account.scope();
        if (result.ok && !delivery.text.trimmed().isEmpty() && !spec.settings.incognito && now
            && now->userId == spec.scope.userId)
            m_services.clipboard.recordText(delivery.text, u"kivi"_s);
        if ((result.ok && (result.submitted || !delivery.pressReturn)) || m_last.takeId != takeId)
            return;
        Message why = result.error;
        if (why.isEmpty()) {
            if (result.ok)
                why = {QT_TRANSLATE_NOOP("Kivi", "Kivi could not press Enter.")};
            else if (spec.kind == Kind::Edit)
                why = {QT_TRANSLATE_NOOP("Kivi", "Could not paste the edited text.")};
            else
                why = {QT_TRANSLATE_NOOP("Kivi", "Could not paste the text.")};
        }
        m_services.notices.error(why);
        publish();
    };
    m_services.desktop.deliver(delivery, [self = QPointer<Controller>(this), done](const DeliveryResult &result) {
        if (self)
            done(result);
    });
}

// What the rest of the service reports

void Controller::takeDeleted(const QString &takeId) {
    m_retryQueue.removeAll(takeId);
    if (m_take && m_take->id() == takeId)
        stopRunningRetry(u"deleted"_s);
    if (m_last.takeId == takeId)
        m_last.retryable = false;
    publish();
    startNextRetry();
}

void Controller::historyCleared() {
    stopRetries(u"deleted"_s);
    m_last.retryable = false;
    publish();
}

void Controller::accountDataDeleted(const DeletionPurge &purge) {
    const auto gone = [this](const QString &takeId) {
        return !m_services.history.contains(takeId) && !m_services.recordings.contains(takeId);
    };
    m_retryQueue.removeIf(gone);
    if (m_take && gone(m_take->id()))
        stopRunningRetry(u"deleted"_s);
    if (purge.accountWide
        || (purge.orgId == m_last.scope.orgId && purge.workspaceId == m_last.scope.workspaceId)) {
        const bool textDeleted = !m_last.at.isValid() || m_last.at < purge.beforeUtc;
        if (textDeleted) {
            m_last.text.clear();
            m_last.raw.clear();
        }
        if (!m_take && (textDeleted || m_last.retryable) && gone(m_last.takeId)) {
            m_last.takeId.clear();
            m_last.status.clear();
            m_last.warning.clear();
            m_last.retryable = false;
        }
    }
    publish();
    startNextRetry();
}

void Controller::recordingsDiscarded() {
    stopRetries(u"retention_off"_s);
    m_last.retryable = false;
    publish();
}

void Controller::scopeChanged() {
    stopRetries(u"workspace_changed"_s);
    publish();
}

void Controller::signedOut() {
    QQueue<PendingCommand> unanswered = std::exchange(m_waiting, {});
    if (m_preparing)
        unanswered.prepend({TakeCommand::EditStart, {}, m_preparing->reply});
    m_preparing.reset();
    m_retryQueue.clear();
    leaveSlot(u"sign_out"_s);
    m_last = {};
    clearNotices();
    publish();
    for (const PendingCommand &pending : std::as_const(unanswered))
        pending.reply(false, {}, signInFirst(pending.command));
}

// State

void Controller::clearNotices() {
    m_last.warning.clear();
    m_services.notices.clearError();
}

QString Controller::phase() const {
    if (!m_take)
        return u"idle"_s;
    switch (m_take->slot().stage) {
    case Stage::Authorizing:
    case Stage::Connecting:
        return u"connecting"_s;
    case Stage::Listening:
        return u"listening"_s;
    case Stage::Finishing:
        return u"finishing"_s;
    case Stage::Requesting:
        return m_take->spec().kind == Kind::TextRetry ? u"connecting"_s : u"finishing"_s;
    }
    Q_UNREACHABLE_RETURN(QString());
}

void Controller::publish() {
    m_phase = phase();
    m_services.setDictating(m_phase == "connecting"_L1 || m_phase == "listening"_L1);
    emit changed();
}

TakeSnapshot Controller::snapshot() const {
    TakeSnapshot snapshot;
    snapshot.phase = m_phase;
    snapshot.partial = m_take ? m_take->partialText() : QString();
    snapshot.lastText = m_last.text;
    snapshot.lastRaw = m_last.raw;
    snapshot.outputWarning = m_last.warning;
    snapshot.lastTakeStatus = m_last.status;
    snapshot.lastTakeId = m_last.takeId;
    snapshot.lastTakeRetryable = m_last.retryable;
    snapshot.retrying = retrying();
    return snapshot;
}

} // namespace kivi::take
