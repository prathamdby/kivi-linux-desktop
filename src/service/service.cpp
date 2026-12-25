#include "service/service.h"

#include <QJsonArray>

#include "core/paths.h"

using namespace Qt::StringLiterals;

namespace kivi::service {
namespace {

constexpr int kHistoryShown = 100;

} // namespace

Service::Service(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)),
      m_history(std::make_unique<HistoryStore>(KiviPaths::historyFile())),
      m_recordings(std::make_unique<Kivi::RetainedAudioStore>(KiviPaths::dataDir() + u"/retained-audio"_s)),
      m_clipboard(std::make_unique<Kivi::ClipboardHistory>(KiviPaths::dataDir() + u"/clipboard-history.json"_s)) {
    m_desktop = m_config.makeDesktop();
    m_textRing = std::make_unique<store::TextRing>(KiviPaths::textRingFile());
    m_pasteLast = std::make_unique<PasteLast>(*m_textRing, m_settings, *m_desktop, [this] { return pasteLastAllowed(); },
                                              this);
    m_account = m_config.makeAccount(AccountParts{m_config.endpoints, m_config.timings, m_settings, *m_history,
                                                  *m_recordings, *m_clipboard, *this});
    m_take = m_config.makeTake(TakeParts{
        m_settings, *m_history, *m_recordings, *m_clipboard, *m_account, *m_desktop, *this, m_config.endpoints,
        m_config.timings, [this](CuePlayer::Cue cue) { m_cues.play(cue); },
        [this](bool dictating) { m_playback.setDictating(dictating); }});
    m_account->setTake(*m_take);
    m_clipboardSync = std::make_unique<ClipboardSync>(*m_clipboard, m_settings, *m_account, *m_desktop, m_server);
    m_keyboard = std::make_unique<Keyboard>(*m_desktop, *m_take, m_settings, m_server);
    connect(m_keyboard.get(), &Keyboard::pasteLastPressed, m_pasteLast.get(), &PasteLast::paste);

    m_cues.setEnabled(m_settings.current().sounds);
    m_playback.setMode(Kivi::playbackModeFromString(m_settings.current().audioWhenDictating));

    registerTopics();
    registerCommands();
    m_account->registerCommands(m_server);
    publishChanges();
}

// Teardown reaches no window, and no module reaches one that is already gone.
Service::~Service() {
    m_server.close();
    m_take->disconnect(this);
    m_account->disconnect(this);
    m_clipboardSync.reset();
    m_keyboard.reset();
    m_take.reset();
    m_account.reset();
    m_pasteLast.reset();
    m_desktop.reset();
}

void Service::publishChanges() {
    connect(&m_server, &ipc::Server::shutdownRequested, this, &Service::shutdownRequested);
    connect(m_take.get(), &TakePort::changed, this, [this] { m_server.publish(u"state"_s); });
    connect(m_take.get(), &TakePort::historyChanged, this, [this] {
        rememberLatest();
        m_server.publish(u"history"_s);
    });
    connect(m_pasteLast.get(), &PasteLast::errorChanged, this, [this] { m_server.publish(u"state"_s); });
    connect(m_take.get(), &TakePort::level, this, [this](double value) {
        m_server.publish(u"level"_s, {{u"level"_s, qBound(0.0, value, 1.0)}});
    });
    connect(m_account.get(), &AccountModule::signInStateChanged, this, [this] { m_server.publish(u"state"_s); });
    connect(m_account.get(), &AccountModule::historyChanged, this, [this] { m_server.publish(u"history"_s); });
    connect(m_account.get(), &AccountModule::scopeChanged, this, [this] {
        applyScope();
        m_take->scopeChanged();
        m_clipboardSync->sync();
        m_server.publish(u"history"_s);
    });
}

bool Service::listen() {
    KiviPaths::ensureDir(KiviPaths::configDir());
    KiviPaths::ensureDir(KiviPaths::dataDir());
    KiviPaths::ensureDir(KiviPaths::runtimeDir());
    if (!m_server.listen(KiviPaths::socketPath()))
        return false;
    applyScope();
    m_account->start();
    m_clipboardSync->sync();
    watchDesktop();
    m_cues.prewarm();
    return true;
}

void Service::error(const Message &message) {
    m_error = message;
    m_server.publish(u"state"_s);
}

void Service::clearError() { m_error = {}; }

// The `status` result. A `state` event adds what a window needs to translate the error.
QJsonObject Service::stateJson() const {
    const SignInState account = m_account->signInState();
    const TakeSnapshot take = m_take->snapshot();
    return QJsonObject{
        {u"signedIn"_s, account.signedIn},
        {u"email"_s, account.email},
        {u"name"_s, account.name},
        {u"phase"_s, take.phase.isEmpty() ? u"idle"_s : take.phase},
        {u"partial"_s, take.partial},
        {u"lastText"_s, take.lastText},
        {u"lastRaw"_s, take.lastRaw},
        {u"error"_s, m_error.english()},
        {u"outputWarning"_s, take.outputWarning},
        {u"lastTakeStatus"_s, take.lastTakeStatus},
        {u"lastTakeRetryable"_s, take.lastTakeRetryable},
        {u"lastTakeId"_s, take.lastTakeId},
        {u"retrying"_s, take.retrying},
        {u"pendingEmail"_s, account.pendingEmail},
        {u"otpSent"_s, account.otpSent},
        {u"busy"_s, account.busy},
        {u"oauthPending"_s, account.oauthPending},
        {u"settings"_s, m_settings.current().toJson()},
        {u"pasteLastError"_s, m_pasteLast->error().english()},
    };
}

QJsonArray Service::historyItems(int limit, const QString &query) const {
    const QSet<QString> retryable = m_take->retryableTakes();
    QJsonArray items;
    const QVariantList rows = m_history->list(limit, query);
    for (const QVariant &value : rows) {
        QVariantMap row = value.toMap();
        row.insert(u"canRetry"_s, retryable.contains(row.value(u"id"_s).toString()));
        items.append(QJsonObject::fromVariantMap(row));
    }
    return items;
}

QJsonObject Service::desktopJson() const {
    QJsonArray jobs;
    for (const DesktopStatus &status : m_desktopStatus) {
        QJsonObject job{{u"job"_s, status.job},
                        {u"ok"_s, status.ok},
                        {u"detail"_s, status.detail.english()},
                        {u"bindings"_s, QJsonArray::fromStringList(status.bindings)}};
        if (!status.detail.source.isEmpty()) {
            job.insert(u"detailSource"_s, QString::fromUtf8(status.detail.source));
            job.insert(u"detailArgs"_s, QJsonArray::fromStringList(status.detail.args));
        }
        jobs.append(job);
    }
    return QJsonObject{{u"jobs"_s, jobs}};
}

void Service::registerTopics() {
    m_server.topic(u"state"_s, [this] {
        QJsonObject state = stateJson();
        ipc::insertError(state, m_error, true);
        return QJsonObject{{u"state"_s, state}};
    });
    m_server.topic(u"history"_s, [this] { return QJsonObject{{u"items"_s, historyItems(kHistoryShown)}}; });
    m_server.topic(u"desktop"_s, [this] { return desktopJson(); });
}

void Service::registerCommands() {
    m_server.on(u"status"_s, ipc::Access::Control,
                [this](const QJsonObject &, Reply reply) { reply(true, stateJson(), {}); });
    registerTakeCommand(u"start"_s, ipc::Access::Control, TakeCommand::Start);
    registerTakeCommand(u"stop"_s, ipc::Access::Control, TakeCommand::Stop);
    registerTakeCommand(u"toggle"_s, ipc::Access::Control, TakeCommand::Toggle);
    registerTakeCommand(u"cancel"_s, ipc::Access::Control, TakeCommand::Cancel);
    registerTakeCommand(u"edit_start"_s, ipc::Access::Control, TakeCommand::EditStart);
    registerTakeCommand(u"edit_stop"_s, ipc::Access::Control, TakeCommand::EditStop);
    registerTakeCommand(u"edit_toggle"_s, ipc::Access::Control, TakeCommand::EditToggle);
    registerTakeCommand(u"edit_cancel"_s, ipc::Access::Control, TakeCommand::EditCancel);
    registerTakeCommand(u"take_retry"_s, ipc::Access::App, TakeCommand::Retry);
    registerTakeCommand(u"take_retry_all"_s, ipc::Access::App, TakeCommand::RetryAll);

    m_server.command(u"settings_set"_s, [this](const QJsonObject &request, Reply reply) {
        const QJsonValue changes = request.value(u"settings"_s);
        if (!changes.isObject()) {
            reply(false, {}, Message::text(u"Missing settings."_s));
            return;
        }
        applySettings(changes.toObject());
        reply(true, stateJson(), {});
        m_server.publish(u"state"_s);
    });
    m_server.command(u"clear_error"_s, [this](const QJsonObject &, Reply reply) {
        m_error = {};
        reply(true, stateJson(), {});
        m_server.publish(u"state"_s);
    });
    m_server.command(u"desktop_request_access"_s, [this](const QJsonObject &, Reply reply) {
        m_desktop->requestAccess();
        reply(true, {}, {});
    });
    registerHistoryCommands();
}

void Service::registerTakeCommand(const QString &name, ipc::Access access, TakeCommand command) {
    m_server.on(name, access, [this, command](const QJsonObject &request, Reply reply) {
        m_take->command(command, request.value(u"takeId"_s).toString(),
                        [this, reply](bool ok, const QJsonObject &, const Message &error) {
                            // The take answers what was waiting even while it is being destroyed.
                            reply(ok, ok && m_take ? stateJson() : QJsonObject(), error);
                        });
    });
}

void Service::registerHistoryCommands() {
    m_server.command(u"history_list"_s, [this](const QJsonObject &request, Reply reply) {
        const int limit = request.value(u"limit"_s).toInt(kHistoryShown);
        const QString query = request.value(u"query"_s).toString();
        reply(true, {{u"items"_s, historyItems(limit, query)}}, {});
    });
    m_server.command(u"history_delete"_s, [this](const QJsonObject &request, Reply reply) {
        const QString takeId = request.value(u"takeId"_s).toString();
        if (!takeId.isEmpty()) {
            m_recordings->remove(takeId);
            m_history->remove(takeId);
            m_take->takeDeleted(takeId);
        }
        reply(true, {}, {});
        m_server.publish(u"history"_s);
    });
    m_server.command(u"history_clear"_s, [this](const QJsonObject &, Reply reply) {
        const std::optional<AccountScope> scope = m_account->scope();
        m_history->clear();
        m_recordings->clearOwner(scope ? scope->userId : QString());
        m_take->historyCleared();
        reply(true, {}, {});
        m_server.publish(u"state"_s);
        m_server.publish(u"history"_s);
    });
}

void Service::applySettings(const QJsonObject &changes) {
    const bool retained = m_settings.current().retainFailedTakeAudio;
    m_settings.apply(changes);
    const Settings &settings = m_settings.current();
    if (retained && !settings.retainFailedTakeAudio) {
        m_recordings->clearAll();
        m_take->recordingsDiscarded();
        m_server.publish(u"history"_s);
    }
    m_cues.setEnabled(settings.sounds);
    m_playback.setMode(Kivi::playbackModeFromString(settings.audioWhenDictating));
    m_textRing->setIncognito(settings.incognito);
    m_clipboardSync->sync();
}

// History belongs to the signed-in account and workspace; rows written before
// accounts existed become theirs.
void Service::applyScope() {
    if (const std::optional<AccountScope> scope = m_account->scope(); scope && !scope->userId.isEmpty()) {
        m_history->setOwner(scope->userId, scope->orgId, scope->workspaceId);
        m_history->claimUnclaimed(scope->userId, scope->orgId, scope->workspaceId);
    } else {
        m_history->setOwner(QString(), QString(), QString());
    }
    m_textRing->setScope(m_account->scope());
    rememberLatest();
}

void Service::watchDesktop() {
    m_keyboard->start();
    m_desktop->status(this, [this](const QList<DesktopStatus> &status) {
        m_desktopStatus = status;
        m_server.publish(u"desktop"_s);
    });
}

bool Service::pasteLastAllowed() const {
    if (!m_account->signInState().signedIn)
        return false;
    const QString phase = m_take->snapshot().phase;
    return phase.isEmpty() || phase == QLatin1String("idle");
}

void Service::rememberLatest() {
    const QVariantList rows = m_history->list(20);
    for (const QVariant &value : rows) {
        const QVariantMap row = value.toMap();
        const QString mode = row.value(QStringLiteral("mode")).toString();
        if (mode != QLatin1String("dictate") && mode != QLatin1String("edit")
            && mode != QLatin1String("dictateEdit"))
            continue;
        const QString status = row.value(QStringLiteral("status")).toString();
        if (status == QLatin1String("rawOnly") || status == QLatin1String("audioPending"))
            continue;
        const QString formatted = row.value(QStringLiteral("formatted_text")).toString();
        const QString raw = row.value(QStringLiteral("raw_text")).toString();
        const QString text = formatted.trimmed().isEmpty() ? raw : formatted;
        if (text.trimmed().isEmpty())
            continue;
        m_textRing->remember(text);
        return;
    }
}

} // namespace kivi::service
