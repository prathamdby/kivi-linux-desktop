#include "service/service.h"

#include <QJsonArray>
#include <QPointer>

#include "core/paths.h"

namespace kivi::service {
namespace {

constexpr int kHistoryShown = 100;

Message signInForClipboard() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Sign in to manage clipboard history."), {}, {}};
}

Message missingClipboardText() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Missing clipboard text."), {}, {}};
}

Message unknownClipboardSource() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Unknown clipboard source."), {}, {}};
}

bool knownSource(const QString &source) {
    return source == QLatin1String("kivi") || source == QLatin1String("general");
}

} // namespace

Service::Service(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)),
      m_history(std::make_unique<HistoryStore>(KiviPaths::historyFile())),
      m_recordings(std::make_unique<Kivi::RetainedAudioStore>(KiviPaths::dataDir() + QStringLiteral("/retained-audio"))),
      m_clipboard(std::make_unique<Kivi::ClipboardHistory>(KiviPaths::dataDir()
                                                           + QStringLiteral("/clipboard-history.json"))) {
    m_desktop = m_config.makeDesktop();
    m_account = m_config.makeAccount(AccountParts{m_config.endpoints, m_config.timings, m_settings, *m_history,
                                                  *m_recordings, *m_clipboard, *this});
    m_take = m_config.makeTake(TakeParts{
        m_settings, *m_history, *m_recordings, *m_clipboard, *m_account, *m_desktop, *this, m_config.endpoints,
        m_config.timings, [this](CuePlayer::Cue cue) { m_cues.play(cue); },
        [this](bool dictating) { m_playback.setDictating(dictating); }});
    m_account->setTake(*m_take);

    m_cues.setEnabled(m_settings.current().sounds);
    m_playback.setMode(Kivi::playbackModeFromString(m_settings.current().audioWhenDictating));

    registerCommands();
    m_account->registerCommands(m_server);

    connect(&m_server, &ipc::Server::shutdownRequested, this, &Service::shutdownRequested);
    connect(m_take.get(), &TakePort::changed, this, [this] { m_server.publish(QStringLiteral("state")); });
    connect(m_take.get(), &TakePort::historyChanged, this, [this] { m_server.publish(QStringLiteral("history")); });
    connect(m_take.get(), &TakePort::level, this, [this](double value) {
        m_server.publish(QStringLiteral("level"), {{QStringLiteral("level"), qBound(0.0, value, 1.0)}});
    });
    connect(m_account.get(), &AccountModule::signInStateChanged, this,
            [this] { m_server.publish(QStringLiteral("state")); });
    connect(m_account.get(), &AccountModule::historyChanged, this,
            [this] { m_server.publish(QStringLiteral("history")); });
    connect(m_account.get(), &AccountModule::scopeChanged, this, [this] {
        applyScope();
        m_take->scopeChanged();
        syncClipboard();
        m_server.publish(QStringLiteral("history"));
    });
    connect(m_clipboard.get(), &Kivi::ClipboardHistory::changed, this,
            [this] { m_server.publish(QStringLiteral("clipboard")); });
}

Service::~Service() {
    // The take uses the account, the desktop and the stores until it is gone.
    m_take.reset();
    m_account.reset();
    m_desktop.reset();
}

bool Service::listen() {
    KiviPaths::ensureDir(KiviPaths::configDir());
    KiviPaths::ensureDir(KiviPaths::dataDir());
    KiviPaths::ensureDir(KiviPaths::runtimeDir());
    if (!m_server.listen(KiviPaths::socketPath()))
        return false;
    applyScope();
    m_account->start();
    syncClipboard();
    watchDesktop();
    m_cues.prewarm();
    return true;
}

void Service::error(const Message &message) {
    m_error = message;
    m_server.publish(QStringLiteral("state"));
}

void Service::clearError() {
    if (m_error.isEmpty())
        return;
    m_error = {};
    m_server.publish(QStringLiteral("state"));
}

// The `status` result. A `state` event adds what a window needs to translate the error.
QJsonObject Service::stateJson() const {
    const SignInState account = m_account->signInState();
    const TakeSnapshot take = m_take->snapshot();
    return QJsonObject{
        {QStringLiteral("signedIn"), account.signedIn},
        {QStringLiteral("email"), account.email},
        {QStringLiteral("name"), account.name},
        {QStringLiteral("phase"), take.phase.isEmpty() ? QStringLiteral("idle") : take.phase},
        {QStringLiteral("partial"), take.partial},
        {QStringLiteral("lastText"), take.lastText},
        {QStringLiteral("lastRaw"), take.lastRaw},
        {QStringLiteral("error"), m_error.english()},
        {QStringLiteral("outputWarning"), take.outputWarning},
        {QStringLiteral("lastTakeStatus"), take.lastTakeStatus},
        {QStringLiteral("lastTakeRetryable"), take.lastTakeRetryable},
        {QStringLiteral("lastTakeId"), take.lastTakeId},
        {QStringLiteral("retrying"), take.retrying},
        {QStringLiteral("pendingEmail"), account.pendingEmail},
        {QStringLiteral("otpSent"), account.otpSent},
        {QStringLiteral("busy"), account.busy},
        {QStringLiteral("oauthPending"), account.oauthPending},
        {QStringLiteral("settings"), m_settings.current().toJson()},
    };
}

QJsonArray Service::historyItems(int limit, const QString &query) const {
    const QSet<QString> retryable = m_take->retryableTakes();
    QJsonArray items;
    const QVariantList rows = m_history->list(limit, query);
    for (const QVariant &value : rows) {
        QVariantMap row = value.toMap();
        row.insert(QStringLiteral("canRetry"), retryable.contains(row.value(QStringLiteral("id")).toString()));
        items.append(QJsonObject::fromVariantMap(row));
    }
    return items;
}

QJsonObject Service::clipboardJson() const {
    const Message error = m_clipboardError.isEmpty() ? Message::text(m_clipboard->persistenceError()) : m_clipboardError;
    QJsonObject object{
        {QStringLiteral("rows"), QJsonArray::fromVariantList(m_clipboard->rows())},
        {QStringLiteral("count"), m_clipboard->count()},
        {QStringLiteral("enabled"), m_settings.current().clipboardHistory && signedIn()},
        {QStringLiteral("owner"), m_clipboard->owner()},
        {QStringLiteral("loading"), false},
    };
    ipc::insertError(object, error, true);
    return object;
}

void Service::registerCommands() {
    m_server.topic(QStringLiteral("state"), [this] {
        QJsonObject state = stateJson();
        ipc::insertError(state, m_error, true);
        return QJsonObject{{QStringLiteral("state"), state}};
    });
    m_server.topic(QStringLiteral("history"),
                   [this] { return QJsonObject{{QStringLiteral("items"), historyItems(kHistoryShown)}}; });
    m_server.topic(QStringLiteral("clipboard"), [this] { return clipboardJson(); });
    m_server.topic(QStringLiteral("desktop"), [this] {
        QJsonArray jobs;
        for (const DesktopStatus &status : std::as_const(m_desktopStatus)) {
            QJsonObject job{{QStringLiteral("job"), status.job},
                            {QStringLiteral("ok"), status.ok},
                            {QStringLiteral("detail"), status.detail.english()},
                            {QStringLiteral("bindings"), QJsonArray::fromStringList(status.bindings)}};
            if (status.detail.source) {
                job.insert(QStringLiteral("detailSource"), QString::fromUtf8(status.detail.source));
                job.insert(QStringLiteral("detailArgs"), QJsonArray::fromStringList(status.detail.args));
            }
            jobs.append(job);
        }
        return QJsonObject{{QStringLiteral("jobs"), jobs}};
    });

    m_server.on(QStringLiteral("status"), ipc::Access::Control,
                [this](const QJsonObject &, Reply reply) { reply(true, stateJson(), {}); });
    registerTakeCommand(QStringLiteral("start"), ipc::Access::Control, TakeCommand::Start);
    registerTakeCommand(QStringLiteral("stop"), ipc::Access::Control, TakeCommand::Stop);
    registerTakeCommand(QStringLiteral("toggle"), ipc::Access::Control, TakeCommand::Toggle);
    registerTakeCommand(QStringLiteral("cancel"), ipc::Access::Control, TakeCommand::Cancel);
    registerTakeCommand(QStringLiteral("edit_start"), ipc::Access::Control, TakeCommand::EditStart);
    registerTakeCommand(QStringLiteral("edit_stop"), ipc::Access::Control, TakeCommand::EditStop);
    registerTakeCommand(QStringLiteral("edit_toggle"), ipc::Access::Control, TakeCommand::EditToggle);
    registerTakeCommand(QStringLiteral("edit_cancel"), ipc::Access::Control, TakeCommand::EditCancel);
    registerTakeCommand(QStringLiteral("take_retry"), ipc::Access::App, TakeCommand::Retry);
    registerTakeCommand(QStringLiteral("take_retry_all"), ipc::Access::App, TakeCommand::RetryAll);

    m_server.command(QStringLiteral("settings_set"), [this](const QJsonObject &request, Reply reply) {
        const QJsonValue changes = request.value(QStringLiteral("settings"));
        if (!changes.isObject()) {
            reply(false, {}, Message::text(QStringLiteral("Missing settings.")));
            return;
        }
        applySettings(changes.toObject());
        reply(true, stateJson(), {});
        m_server.publish(QStringLiteral("state"));
    });
    m_server.command(QStringLiteral("clear_error"), [this](const QJsonObject &, Reply reply) {
        m_error = {};
        reply(true, stateJson(), {});
        m_server.publish(QStringLiteral("state"));
    });
    m_server.command(QStringLiteral("desktop_request_access"), [this](const QJsonObject &, Reply reply) {
        m_desktop->requestAccess();
        reply(true, {}, {});
    });
    registerHistoryCommands();
    registerClipboardCommands();
}

void Service::registerTakeCommand(const QString &name, ipc::Access access, TakeCommand command) {
    m_server.on(name, access, [this, command](const QJsonObject &request, Reply reply) {
        m_take->command(command, request.value(QStringLiteral("takeId")).toString(),
                        [this, reply](bool ok, const QJsonObject &, const Message &error) {
                            reply(ok, ok ? stateJson() : QJsonObject(), error);
                        });
    });
}

void Service::registerHistoryCommands() {
    m_server.command(QStringLiteral("history_list"), [this](const QJsonObject &request, Reply reply) {
        const int limit = request.value(QStringLiteral("limit")).toInt(kHistoryShown);
        const QString query = request.value(QStringLiteral("query")).toString();
        reply(true, {{QStringLiteral("items"), historyItems(limit, query)}}, {});
    });
    m_server.command(QStringLiteral("history_delete"), [this](const QJsonObject &request, Reply reply) {
        const QString takeId = request.value(QStringLiteral("takeId")).toString();
        if (!takeId.isEmpty()) {
            m_recordings->remove(takeId);
            m_history->remove(takeId);
            m_take->takeDeleted(takeId);
        }
        reply(true, {}, {});
        m_server.publish(QStringLiteral("history"));
    });
    m_server.command(QStringLiteral("history_clear"), [this](const QJsonObject &, Reply reply) {
        const std::optional<AccountScope> scope = m_account->scope();
        m_history->clear();
        m_recordings->clearOwner(scope ? scope->userId : QString());
        m_take->historyCleared();
        reply(true, {}, {});
        m_server.publish(QStringLiteral("state"));
        m_server.publish(QStringLiteral("history"));
    });
}

void Service::registerClipboardCommands() {
    // Every clipboard command needs a sign-in and replies with the history.
    const auto signedInCommand = [this](const QString &name, ipc::Access access,
                                        std::function<void(const QJsonObject &, const Reply &)> run) {
        m_server.on(name, access, [this, run = std::move(run)](const QJsonObject &request, Reply reply) {
            if (!signedIn()) {
                reply(false, {}, signInForClipboard());
                return;
            }
            run(request, reply);
        });
    };

    signedInCommand(QStringLiteral("clipboard_get"), ipc::Access::App,
                    [this](const QJsonObject &, const Reply &reply) { reply(true, clipboardJson(), {}); });
    signedInCommand(QStringLiteral("clipboard_record"), ipc::Access::Control,
                    [this](const QJsonObject &request, const Reply &reply) {
        QString source = request.value(QStringLiteral("source")).toString();
        if (source.isEmpty())
            source = QStringLiteral("general");
        const QString text = request.value(QStringLiteral("text")).toString();
        if (!knownSource(source)) {
            reply(false, {}, unknownClipboardSource());
            return;
        }
        if (text.isEmpty()) {
            reply(false, {}, missingClipboardText());
            return;
        }
        const Settings &settings = m_settings.current();
        const bool ours = source == QLatin1String("general") && m_desktop->wroteToClipboard(text);
        if (settings.clipboardHistory && !settings.incognito && !ours)
            m_clipboard->recordText(text, source);
        reply(true, clipboardJson(), {});
    });
    signedInCommand(QStringLiteral("clipboard_remove"), ipc::Access::App,
                    [this](const QJsonObject &request, const Reply &reply) {
        const QString text = request.value(QStringLiteral("text")).toString();
        if (text.isEmpty()) {
            reply(false, {}, missingClipboardText());
            return;
        }
        m_clipboard->removeText(text);
        reply(true, clipboardJson(), {});
    });
    signedInCommand(QStringLiteral("clipboard_clear"), ipc::Access::App,
                    [this](const QJsonObject &, const Reply &reply) {
        m_clipboard->clear();
        reply(true, clipboardJson(), {});
    });
    signedInCommand(QStringLiteral("clipboard_copy"), ipc::Access::App,
                    [this](const QJsonObject &request, const Reply &reply) {
        const QString text = request.value(QStringLiteral("text")).toString();
        const QString source = request.value(QStringLiteral("source")).toString();
        if (text.isEmpty()) {
            reply(false, {}, missingClipboardText());
            return;
        }
        if (!source.isEmpty() && !knownSource(source)) {
            reply(false, {}, unknownClipboardSource());
            return;
        }
        m_desktop->copy(text, [service = QPointer<Service>(this), text, source, reply](bool ok) {
            if (!service)
                return;
            if (!ok) {
                reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Could not copy to the clipboard."), {}, {}});
                return;
            }
            const Settings &settings = service->m_settings.current();
            if (!source.isEmpty() && !settings.incognito && settings.clipboardHistory)
                service->m_clipboard->recordText(text, source);
            reply(true, service->clipboardJson(), {});
        });
    });
}

void Service::applySettings(const QJsonObject &changes) {
    const bool retained = m_settings.current().retainFailedTakeAudio;
    m_settings.apply(changes);
    const Settings &settings = m_settings.current();
    if (retained && !settings.retainFailedTakeAudio) {
        m_recordings->clearAll();
        m_take->recordingsDiscarded();
        m_server.publish(QStringLiteral("history"));
    }
    m_cues.setEnabled(settings.sounds);
    m_playback.setMode(Kivi::playbackModeFromString(settings.audioWhenDictating));
    syncClipboard();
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
}

void Service::syncClipboard() {
    const Settings &settings = m_settings.current();
    const std::optional<AccountScope> scope = m_account->scope();
    m_clipboard->setIncognito(settings.incognito);
    m_clipboard->setOwner(scope ? scope->userId : QString());
    m_clipboard->setEnabled(settings.clipboardHistory && scope.has_value());

    const bool watch = settings.clipboardHistory && !settings.incognito && scope.has_value();
    if (!watch || !m_watching) {
        m_clipboardError = {};
        m_watching = watch;
        m_desktop->watchClipboard(watch, this, [this](const QString &text, const Message &failure) {
            copied(text, failure);
        });
    }
    m_server.publish(QStringLiteral("clipboard"));
}

void Service::copied(const QString &text, const Message &failure) {
    if (!failure.isEmpty()) {
        m_watching = false;
        m_clipboardError = failure;
        m_server.publish(QStringLiteral("clipboard"));
        return;
    }
    const Settings &settings = m_settings.current();
    if (signedIn() && settings.clipboardHistory && !settings.incognito && !m_desktop->wroteToClipboard(text))
        m_clipboard->recordText(text, QStringLiteral("general"));
}

void Service::watchDesktop() {
    m_desktop->watchHotkeys(this, [this](const HotkeyEvent &event) { press(event); });
    m_desktop->status(this, [this](const QList<DesktopStatus> &status) {
        m_desktopStatus = status;
        m_server.publish(QStringLiteral("desktop"));
    });
}

// A refusal reaches the person through the notice the take raises.
void Service::press(const HotkeyEvent &event) {
    const bool edit = event.action == HotkeyEvent::Edit;
    const TakeCommand command = event.pressed ? (edit ? TakeCommand::EditStart : TakeCommand::Start)
                                              : (edit ? TakeCommand::EditStop : TakeCommand::Stop);
    m_take->command(command, {}, [](bool, const QJsonObject &, const Message &) {});
}

} // namespace kivi::service
