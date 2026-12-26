#include "take/take.h"

#include "core/timings.h"
#include "store/settings_store.h"
#include "take/edit_request.h"
#include "take/wire.h"

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

QString nameOf(const std::optional<FocusedWindow> &window) {
    if (!window)
        return {};
    return window->appId.isEmpty() ? window->title : window->appId;
}

QString firstOf(const QString &value, const QString &fallback) {
    return value.isEmpty() ? fallback : value;
}

} // namespace

Take::Take(Spec spec, Services services, QObject *parent)
    : QObject(parent), m_spec(std::move(spec)), m_services(services),
      m_stage(m_spec.kind == Kind::TextRetry ? Stage::Requesting : Stage::Authorizing),
      m_id(isRetry(m_spec.kind) ? m_spec.retry.original.id : idText(QUuid::createUuid())) {}

Take::~Take() {
    close(QString());
}

void Take::start() {
    if (m_spec.kind == Kind::TextRetry) {
        requestFormatting();
        return;
    }
    const auto onWindow = [this](const std::optional<FocusedWindow> &window) {
        m_window = window;
        m_windowIsKivi = window && m_services.desktop.isKivi(*window);
        if (m_spec.kind == Kind::Dictation)
            prepareVoiceSend();
        if (!m_voiceSend.needsFocusCheck()) {
            m_hasWindow = true;
            onAuthorized();
            return;
        }
        m_services.desktop.sensitivity(m_window, m_services.timings.desktop.sensitiveFocus, m_waiting.get(),
                                       [this](Kivi::SensitiveFocus focus) {
                                           m_voiceSend.focusChecked(focus == Kivi::SensitiveFocus::Sensitive,
                                                                    focus == Kivi::SensitiveFocus::Unknown);
                                           m_hasWindow = true;
                                           onAuthorized();
                                       });
    };
    if (m_spec.kind == Kind::Edit)
        onWindow(m_spec.editTarget);
    else
        m_services.desktop.focusedWindow(m_waiting.get(), onWindow);
    m_services.account.bearer(m_waiting.get(), [this](bool ok, const QString &bearer, const QString &error) {
        if (!ok) {
            refuse(Message::text(error));
            return;
        }
        m_bearer = bearer;
        onAuthorized();
    });
}

void Take::refuse(const Message &error) {
    Outcome outcome;
    if (m_session || isRetry(m_spec.kind))
        outcome.record.id = m_id; // a new take with no session never reached the service
    if (m_spec.kind == Kind::RecordingRetry)
        outcome.status = u"failed"_s;
    outcome.error = error;
    finish(outcome);
}

void Take::onAuthorized() {
    if (!m_bearer || !m_hasWindow)
        return;
    const TakeRecord &original = m_spec.retry.original;
    // Kivi's own window keeps its name in History and on the server, whatever its app ID.
    const QString kivi = u"kivi"_s;
    m_appName = firstOf(original.appName, m_windowIsKivi ? kivi : nameOf(m_window));
    m_appClass = firstOf(original.appClass, m_windowIsKivi ? kivi : m_window ? m_window->appId : QString());
    openSession();
}

void Take::prepareVoiceSend() {
    VoiceSendTarget target;
    if (m_window) {
        target.valid = true;
        target.hasId = !m_window->id.isEmpty();
        target.hasPid = m_window->pid > 0;
        target.hasTitle = !m_window->title.isEmpty();
        target.hasApp = !m_window->appId.isEmpty();
        target.self = m_windowIsKivi;
        target.sensitive = m_services.desktop.isSensitive(*m_window);
        target.terminal = m_services.desktop.isTerminal(*m_window);
    }
    m_voiceSend = VoiceSend(m_spec.settings, target);
}

SessionConfig Take::sessionConfig() const {
    const Settings &settings = m_spec.settings;
    const TakeRecord &original = m_spec.retry.original;
    const bool edit = m_spec.kind == Kind::Edit;
    SessionConfig config;
    config.takeId = m_id;
    config.bearer = *m_bearer;
    config.languageHint = firstOf(original.languageHint, settings.languageHint);
    config.stylePreset = edit ? QString() : firstOf(original.stylePreset, settings.stylePreset);
    config.appName = m_appName;
    config.appClass = m_appClass;
    config.windowTitle = edit ? m_appName : m_window ? m_window->title : QString();
    config.inputDevice = settings.inputDevice;
    config.incognito = isPrivate();
    config.formatting = !edit;
    config.idleTimeoutSecs = settings.idleTimeoutSecs;
    if (m_spec.kind == Kind::RecordingRetry)
        config.replay = Replay{m_spec.retry.pcm};
    config.refreshBearer = [&account = m_services.account](QObject *context, BearerCallback done) {
        account.refreshBearer(context, std::move(done));
    };
    return config;
}

void Take::openSession() {
    m_session = m_services.makeSession(sessionConfig());
    connect(m_session.get(), &Session::listening, this, [this] {
        if (m_stage == Stage::Connecting)
            setStage(Stage::Listening);
    });
    connect(m_session.get(), &Session::finishing, this, [this] { setStage(Stage::Finishing); });
    connect(m_session.get(), &Session::partial, this, &Take::onPartial);
    connect(m_session.get(), &Session::level, this, &Take::level);
    connect(m_session.get(), &Session::completed, this, &Take::onTranscript);
    connect(m_session.get(), &Session::failed, this, &Take::onFailure);
    setStage(Stage::Connecting);
    m_session->start();
}

void Take::setStage(Stage stage) {
    if (m_stage == stage)
        return;
    m_stage = stage;
    emit stageChanged();
}

void Take::onPartial(const QString &text) {
    m_partial = text;
    if (m_stage == Stage::Listening && m_voiceSend.shouldStop(text, m_services.settings.current()))
        endSpeech();
    else
        emit partial();
}

void Take::endSpeech() {
    if (m_stage != Stage::Connecting && m_stage != Stage::Listening)
        return;
    setStage(Stage::Finishing);
    m_session->stopCapture();
    if (!m_session) // the microphone failed as it stopped, which ended the take
        return;
    const bool withScreen = m_spec.kind == Kind::Dictation && m_spec.settings.screenContext && !isPrivate()
                            && !m_windowIsKivi;
    if (!withScreen) {
        m_session->finish({});
        return;
    }
    m_services.desktop.screenContext(m_window, m_services.timings.desktop.screenContext, m_waiting.get(),
                                     [this](const Kivi::ScreenContext &screen) {
                                         if (m_session)
                                             m_session->finish(screen);
                                     });
}

bool Take::isPrivate() const {
    return m_spec.settings.incognito && !isRetry(m_spec.kind);
}

TakeRecord Take::newRecord(const QString &status) const {
    TakeRecord record = m_spec.retry.original;
    const Settings &settings = m_spec.settings;
    if (!isRetry(m_spec.kind)) {
        record.id = m_id;
        record.durationMs = m_durationMs;
        record.ownerId = m_spec.scope.userId;
        record.orgId = m_spec.scope.orgId;
        record.workspaceId = m_spec.scope.workspaceId;
    }
    if (!record.createdAt.isValid())
        record.createdAt = QDateTime::currentDateTimeUtc();
    if (m_spec.kind != Kind::TextRetry) {
        record.appName = m_appName;
        record.appClass = m_appClass;
        record.languageHint = firstOf(record.languageHint, settings.languageHint);
        record.stylePreset = firstOf(record.stylePreset, settings.stylePreset);
    }
    record.status = status;
    record.error.clear();
    return record;
}

void Take::onFailure(const Failure &failure) {
    m_durationMs = m_session->elapsedMs();
    Outcome outcome;
    outcome.status = u"failed"_s;
    outcome.failureCode = failure.code;
    outcome.error = failure.message.isEmpty() ? Message::text(failure.code) : failure.message;
    outcome.record = newRecord(outcome.status);
    outcome.record.error = outcome.error.english();
    outcome.reachedService = true;
    outcome.saveRecord = m_spec.kind != Kind::Edit && !isPrivate();
    if (m_spec.kind == Kind::Dictation && !isPrivate())
        outcome.recording = m_session->pcm();
    finish(outcome);
}

void Take::onTranscript(const Transcript &transcript) {
    m_durationMs = m_session->elapsedMs();
    const bool unsafe = transcript.outputSuspect || transcript.formattingDegraded;
    if (m_spec.kind == Kind::Edit) {
        if (unsafe) {
            Outcome outcome;
            outcome.record.id = m_id;
            outcome.status = u"rawOnly"_s;
            outcome.error = {QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't safely finish your edit. Nothing was pasted. Try again.")};
            outcome.warning = outcome.error;
            finish(outcome);
        } else {
            requestEdit(firstOf(transcript.formatted, transcript.raw).trimmed());
        }
    } else if (unsafe) {
        keepRawText(transcript);
    } else {
        finishDictation(transcript);
    }
}

void Take::keepRawText(const Transcript &transcript) {
    const QString raw = transcript.raw.trimmed().isEmpty() ? transcript.formatted : transcript.raw;
    const bool hasRaw = !raw.trimmed().isEmpty();
    Outcome outcome;
    outcome.status = u"rawOnly"_s;
    if (!hasRaw)
        outcome.warning = {QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't safely finish your transcript.")};
    else if (transcript.formattingDegraded)
        outcome.warning = {QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't finish polishing this take. Raw text kept in Kivi.")};
    else
        outcome.warning = {QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't safely finish this take. Raw text kept in Kivi.")};
    outcome.record = newRecord(outcome.status);
    outcome.record.stylePreset = firstOf(transcript.resolvedPreset, outcome.record.stylePreset);
    outcome.record.rawText = raw;
    outcome.record.formattedText.clear();
    outcome.record.error = outcome.warning.english();
    outcome.saveRecord = hasRaw && !isPrivate();
    outcome.hasText = true;
    outcome.text = raw;
    outcome.raw = raw;
    outcome.reachedService = true;
    if (m_spec.kind == Kind::Dictation && !isPrivate())
        outcome.recording = m_session->pcm();
    finish(outcome);
}

void Take::finishDictation(const Transcript &transcript) {
    const Settings &now = m_services.settings.current();
    const VoiceSendDecision voice = m_voiceSend.resolve(transcript.formatted, now);
    const bool empty = voice.matched && voice.text.isEmpty();
    Outcome outcome;
    outcome.status = u"complete"_s;
    outcome.hasText = true;
    outcome.text = voice.matched ? voice.text : firstOf(transcript.formatted, transcript.raw);
    outcome.raw = transcript.raw;
    outcome.warning = voiceSendWarning(voice, transcript.formatted);
    outcome.record = newRecord(outcome.status);
    outcome.record.stylePreset = firstOf(transcript.resolvedPreset, outcome.record.stylePreset);
    outcome.record.rawText = transcript.raw;
    outcome.record.formattedText = outcome.text;
    outcome.saveRecord = !empty && !isPrivate();
    outcome.reachedService = true;
    if (m_spec.kind == Kind::Dictation && !m_windowIsKivi && (!outcome.text.trimmed().isEmpty() || voice.submit)) {
        Delivery delivery;
        delivery.text = outcome.text;
        delivery.target = m_window;
        delivery.autoPaste = now.autoPaste;
        delivery.pressReturn = voice.submit;
        delivery.requireSameWindow = voice.matched;
        delivery.allowTerminalReturn = m_voiceSend.settings().allowTerminals;
        delivery.allowUnverifiedFocus = m_voiceSend.settings().allowUnverifiedFocus;
        outcome.delivery = delivery;
    }
    finish(outcome);
}

void Take::requestEdit(const QString &instruction) {
    if (instruction.isEmpty()) {
        refuse({QT_TRANSLATE_NOOP("Kivi", "I didn't catch the edit instruction. Try again.")});
        return;
    }
    setStage(Stage::Requesting);
    m_services.account.post(u"v1/edit"_s, editRequest(m_spec.selection, instruction, m_appClass, m_appName),
                            m_waiting.get(),
                            [this, instruction](bool ok, int, const QJsonObject &reply, const QString &error) {
                                if (ok)
                                    finishEdit(instruction, reply);
                                else
                                    refuse(Message::text(error));
                            });
}

void Take::finishEdit(const QString &instruction, const QJsonObject &reply) {
    const QString edited = editedText(reply);
    if (edited.isEmpty()) {
        refuse({QT_TRANSLATE_NOOP("Kivi", "Kivi returned an empty edit.")});
        return;
    }
    Outcome outcome;
    outcome.hasText = true;
    outcome.text = edited;
    outcome.raw = instruction;
    outcome.record = newRecord(u"complete"_s);
    outcome.record.mode = u"edit"_s;
    outcome.record.rawText = instruction;
    outcome.record.formattedText = edited;
    outcome.saveRecord = !isPrivate();
    outcome.reachedService = true;
    Delivery delivery;
    delivery.text = edited;
    delivery.target = m_window;
    delivery.targetIsKivi = m_windowIsKivi;
    delivery.autoPaste = m_services.settings.current().autoPaste;
    outcome.delivery = delivery;
    finish(outcome);
}

void Take::requestFormatting() {
    const TakeRecord &original = m_spec.retry.original;
    const QString preset = firstOf(firstOf(original.stylePreset, m_spec.settings.stylePreset), u"casual"_s);
    m_services.account.post(u"v1/format-preview"_s,
                            {{"raw_text"_L1, original.rawText}, {"base_preset"_L1, preset}}, m_waiting.get(),
                            [this, preset](bool ok, int, const QJsonObject &reply, const QString &error) {
                                if (ok) {
                                    finishFormatting(preset, reply);
                                    return;
                                }
                                Outcome outcome;
                                outcome.record.id = m_id;
                                outcome.status = u"rawOnly"_s;
                                outcome.error = error.isEmpty()
                                                    ? Message{QT_TRANSLATE_NOOP("Kivi", "Kivi could not retry this dictation.")}
                                                    : Message::text(error);
                                outcome.warning = outcome.error;
                                outcome.reachedService = true;
                                finish(outcome);
                            });
}

void Take::finishFormatting(const QString &preset, const QJsonObject &reply) {
    const QString formatted = reply.value("formatted"_L1).toString();
    Outcome outcome;
    outcome.record.id = m_id;
    outcome.reachedService = true;
    if (formatted.trimmed().isEmpty() || !declaredClean(reply)) {
        outcome.status = u"rawOnly"_s;
        outcome.error = {QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't safely finish this take. Raw text kept in Kivi.")};
        outcome.warning = outcome.error;
        finish(outcome);
        return;
    }
    outcome.status = u"complete"_s;
    outcome.hasText = true;
    outcome.text = formatted;
    outcome.raw = m_spec.retry.original.rawText;
    outcome.record = newRecord(outcome.status);
    outcome.record.stylePreset = preset;
    outcome.record.formattedText = formatted;
    outcome.saveRecord = true;
    finish(outcome);
}

void Take::finish(const Outcome &outcome) {
    close(QString());
    emit finished(outcome);
}

void Take::close(const QString &reason) {
    m_waiting.reset();
    if (Session *session = m_session.release()) {
        session->disconnect(this);
        session->cancel(reason);
        session->deleteLater();
    }
}

} // namespace kivi::take
