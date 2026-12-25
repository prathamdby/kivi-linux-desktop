#include "service/daemon.h"

#include "core/timings.h"
#include "core/endpoints.h"
#include "account/api.h"
#include "account/auth.h"
#include "store/clipboard.h"
#include "audio/cues.h"
#include "take/dictation.h"
#include "take/edit.h"
#include "store/history.h"
#include "audio/playback.h"
#include "account/memory.h"
#include "core/paths.h"
#include "account/privacy.h"
#include "store/retainedaudio.h"
#include "desktop/screencontext.h"
#include "account/styles.h"
#include "desktop/platform.h"
#include "take/protocol.h"
#include "take/voicetrigger.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <functional>
#include <memory>

namespace {

int scalarCount(const QString &text) {
    int count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
            ++i;
        ++count;
    }
    return count;
}

QString clipboardSuppressionKey(const QString &text) {
    QString normalized = text.normalized(QString::NormalizationForm_C);
    int end = normalized.size();
    while (end > 0 && normalized.at(end - 1).isSpace())
        --end;
    normalized.truncate(end);
    return normalized;
}

QString validateShortcut(const QString &trigger, const QString &replacement, const QString &description) {
    if (trigger.trimmed().isEmpty())
        return QStringLiteral("Say what you'd speak. The trigger can't be empty.");
    if (replacement.trimmed().isEmpty())
        return QStringLiteral("add the text the trigger should expand to");
    if (scalarCount(trigger) > 120)
        return QStringLiteral("triggers max out at 120 characters");
    if (scalarCount(replacement) > 16000)
        return QStringLiteral("replacements max out at 16,000 characters");
    if (scalarCount(description) > 1000)
        return QStringLiteral("descriptions max out at 1,000 characters");
    return QString();
}

Kivi::ScreenTarget screenTargetForWindow(const ActiveWindow &window) {
    Kivi::ScreenTarget target;
    target.pid = window.pid;
    target.appClass = window.className;
    target.appName = window.className;
    target.windowTitle = window.title;
    return target;
}

void resetVoiceSendState(Kivi::VoiceSendSettings *settings, QString *trigger, bool *eligible, bool *pending) {
    *settings = Kivi::VoiceSendSettings();
    trigger->clear();
    *eligible = false;
    *pending = false;
}

} // namespace

KiviDaemon::KiviDaemon(QObject *parent) : QObject(parent) {
    m_settings = Settings::load();
    // Incognito lasts for the running session only, like Kivi's quit behavior.
    m_settings.incognito = false;
    m_auth = new AuthClient(this);
    m_auth->loadSaved();
    connect(m_auth, &AuthClient::tenantChanged, this, &KiviDaemon::applyAccountScope);
    m_history = new HistoryStore(KiviPaths::historyFile());
    m_retainedAudio = new Kivi::RetainedAudioStore(KiviPaths::dataDir() + QStringLiteral("/retained-audio"));
    m_deletion = new DeletionLedger(KiviPaths::dataDir() + QStringLiteral("/deletion.sqlite"),
                                     KiviPaths::dataDir() + QStringLiteral("/wipe-owed.json"));
    m_clipboard = new Kivi::ClipboardHistory(KiviPaths::dataDir() + QStringLiteral("/clipboard-history.json"));
    connect(m_clipboard, &Kivi::ClipboardHistory::changed, this, &KiviDaemon::broadcastClipboard);
    m_cues = new CuePlayer(this);
    m_cues->setEnabled(m_settings.sounds);
    m_playback = new Kivi::PlaybackController(this);
    m_api = new KiviApi(
        [this](KiviApi::BearerCallback callback) { m_auth->currentBearer(callback); },
        [this](KiviApi::BearerCallback callback) { m_auth->forceRefreshBearer(callback); }, this);
    syncPlayback();
}

void KiviDaemon::syncPlayback() {
    if (!m_playback)
        return;
    const bool active = m_phase == QLatin1String("connecting")
                        || m_phase == QLatin1String("listening");
    m_playback->setDictating(active);
    m_playback->setMode(Kivi::playbackModeFromString(m_settings.audioWhenDictating));
}

void KiviDaemon::prewarmCues() {
    m_cues->prewarm();
}

void KiviDaemon::setDictationSessionFactory(DictationSessionFactory factory) {
    m_sessionFactory = std::move(factory);
}

void KiviDaemon::setApiBaseUrlForTests(const QUrl &url) {
    if (m_api)
        m_api->setBaseUrl(url);
}

KiviDaemon::~KiviDaemon() {
    if (m_auth)
        m_auth->cancelGoogleSignIn();
    if (m_session) {
        m_session->disconnect(this);
        m_session->cancel(QStringLiteral("shutdown"));
        m_session = nullptr;
    }
    for (QLocalSocket *socket : std::as_const(m_clients)) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    stopClipboardWatcher();
    m_clients.clear();
    m_buffers.clear();
    if (m_server) {
        m_server->close();
        QLocalServer::removeServer(socketPath());
    }
    if (m_playback) {
        delete m_playback;
        m_playback = nullptr;
    }
    delete m_deletion;
    m_deletion = nullptr;
    delete m_retainedAudio;
    m_retainedAudio = nullptr;
    delete m_history;
    m_history = nullptr;
    if (m_clipboard) {
        m_clipboard->disconnect(this);
        delete m_clipboard;
        m_clipboard = nullptr;
    }
}

QString KiviDaemon::socketPath() const {
    return KiviPaths::socketPath();
}

bool KiviDaemon::listen() {
    KiviPaths::ensureDir(KiviPaths::configDir());
    KiviPaths::ensureDir(KiviPaths::dataDir());
    KiviPaths::ensureDir(KiviPaths::runtimeDir());

    m_ownerLock = std::make_unique<QLockFile>(socketPath() + QStringLiteral(".lock"));
    m_ownerLock->setStaleLockTime(0);
    if (!m_ownerLock->tryLock())
        return false;

    // Never steal a socket from a daemon that is still answering.
    QLocalSocket probe;
    probe.connectToServer(socketPath());
    if (probe.waitForConnected(Kivi::kTimings.ipc.ownerProbe))
        return false;

    QLocalServer::removeServer(socketPath());
    m_server = new QLocalServer(this);
    if (!m_server->listen(socketPath()))
        return false;
    QFile::setPermissions(socketPath(), QFile::ReadOwner | QFile::WriteOwner);
    connect(m_server, &QLocalServer::newConnection, this, &KiviDaemon::onNewConnection);
    applyAccountScope();
    retryOwedPurges();
    reconcileRetainedAudio();
    syncClipboard();
    if (m_auth && m_auth->signedIn()) {
        loadUsage(nullptr, QJsonValue(), false);
        loadPrivacy(nullptr);
    }
    return true;
}

QJsonObject KiviDaemon::settingsJson() const {
    return QJsonObject{
        {QStringLiteral("languageHint"), m_settings.languageHint},
        {QStringLiteral("stylePreset"), m_settings.stylePreset},
        {QStringLiteral("appearance"), m_settings.appearance},
        {QStringLiteral("autoPaste"), m_settings.autoPaste},
        {QStringLiteral("voiceSendEnabled"), m_settings.voiceSendEnabled},
        {QStringLiteral("voiceSendTrigger"), m_settings.voiceSendTrigger},
        {QStringLiteral("voiceSendAutoStop"), m_settings.voiceSendAutoStop},
        {QStringLiteral("voiceSendPressEnter"), m_settings.voiceSendPressEnter},
        {QStringLiteral("voiceSendAllowTerminals"), m_settings.voiceSendAllowTerminals},
        {QStringLiteral("voiceSendAllowUnverifiedFocus"), m_settings.voiceSendAllowUnverifiedFocus},
        {QStringLiteral("inputDevice"), m_settings.inputDevice},
        {QStringLiteral("screenContext"), m_settings.screenContext},
        {QStringLiteral("clipboardHistory"), m_settings.clipboardHistory},
        {QStringLiteral("incognito"), m_settings.incognito},
        {QStringLiteral("retainFailedTakeAudio"), m_settings.retainFailedTakeAudio},
        {QStringLiteral("idleTimeoutSecs"), m_settings.idleTimeoutSecs},
        {QStringLiteral("pillVisibility"), m_settings.pillVisibility},
        {QStringLiteral("pillPosition"), m_settings.pillPosition},
        {QStringLiteral("pillScale"), m_settings.pillScale},
        {QStringLiteral("sounds"), m_settings.sounds},
        {QStringLiteral("audioWhenDictating"), m_settings.audioWhenDictating},
    };
}

QJsonObject KiviDaemon::stateJson() const {
    return QJsonObject{
        {QStringLiteral("signedIn"), m_auth->signedIn()},
        {QStringLiteral("email"), m_auth->email()},
        {QStringLiteral("name"), m_auth->name()},
        {QStringLiteral("phase"), m_phase},
        {QStringLiteral("partial"), m_partial},
        {QStringLiteral("lastText"), m_lastText},
        {QStringLiteral("lastRaw"), m_lastRaw},
        {QStringLiteral("error"), m_error},
        {QStringLiteral("outputWarning"), m_outputWarning},
        {QStringLiteral("lastTakeStatus"), m_lastTakeStatus},
        {QStringLiteral("lastTakeRetryable"), m_lastTakeRetryable},
        {QStringLiteral("lastTakeId"), m_currentTakeId},
        {QStringLiteral("retrying"), m_retryApiActive || !m_retryCurrentId.isEmpty()},
        {QStringLiteral("pendingEmail"), m_pendingEmail},
        {QStringLiteral("otpSent"), m_otpSent},
        {QStringLiteral("busy"), m_busy},
        {QStringLiteral("oauthPending"), m_oauthPending},
        {QStringLiteral("settings"), settingsJson()},
    };
}

void KiviDaemon::onNewConnection() {
    while (m_server->hasPendingConnections()) {
        QLocalSocket *socket = m_server->nextPendingConnection();
        if (!socket)
            break;
        m_clients.append(socket);
        m_buffers.insert(socket, QByteArray());
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] { onDisconnected(socket); });
        sendEvent(socket, QJsonObject{{QStringLiteral("event"), QStringLiteral("state")},
                                      {QStringLiteral("state"), stateJson()}});
        sendEvent(socket, QJsonObject{{QStringLiteral("event"), QStringLiteral("history")},
                                      {QStringLiteral("items"), historyItems(100)}});
        sendEvent(socket, shortcutsEvent());
        sendEvent(socket, clipboardEvent());
        sendEvent(socket, memoryEvent());
        sendEvent(socket, privacyEvent());
        sendEvent(socket, stylesEvent());
        sendEvent(socket, usageEvent());
    }
}

void KiviDaemon::onDisconnected(QLocalSocket *socket) {
    m_clients.removeAll(socket);
    m_buffers.remove(socket);
    socket->deleteLater();
}

void KiviDaemon::onReadyRead(QLocalSocket *socket) {
    QByteArray &buffer = m_buffers[socket];
    buffer.append(socket->readAll());
    int newline = -1;
    while ((newline = buffer.indexOf('\n')) >= 0) {
        const QByteArray line = buffer.left(newline).trimmed();
        buffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (document.isObject())
            handleRequest(socket, document.object());
    }
}

void KiviDaemon::sendEvent(QLocalSocket *socket, const QJsonObject &event) {
    if (!socket || socket->state() != QLocalSocket::ConnectedState)
        return;
    socket->write(QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n');
    socket->flush();
}

void KiviDaemon::broadcastEvent(const QJsonObject &event) {
    const auto clients = m_clients;
    for (QLocalSocket *socket : clients)
        sendEvent(socket, event);
}

void KiviDaemon::broadcastState() {
    broadcastEvent(QJsonObject{{QStringLiteral("event"), QStringLiteral("state")},
                               {QStringLiteral("state"), stateJson()}});
}

QJsonArray KiviDaemon::historyItems(int limit, const QString &query) const {
    QVariantList rows = m_history->list(limit, query);
    QSet<QString> retained;
    if (m_retainedAudio) {
        const QString owner = m_auth && m_auth->signedIn() ? m_auth->userId() : QString();
        for (const QVariant &value : m_retainedAudio->list(owner))
            retained.insert(value.toMap().value(QStringLiteral("takeId")).toString());
    }
    QJsonArray items;
    for (const QVariant &value : rows) {
        QVariantMap row = value.toMap();
        const QString status = row.value(QStringLiteral("status")).toString();
        const bool unfinished = status == QLatin1String("failed") || status == QLatin1String("rawOnly")
                                || status == QLatin1String("suspect")
                                || status == QLatin1String("audioPending");
        const bool hasRaw = !row.value(QStringLiteral("raw_text")).toString().trimmed().isEmpty();
        row.insert(QStringLiteral("canRetry"),
                   unfinished && (hasRaw || retained.contains(row.value(QStringLiteral("id")).toString())));
        items.append(QJsonObject::fromVariantMap(row));
    }
    return items;
}

void KiviDaemon::broadcastHistory() {
    const QJsonArray items = historyItems(100);
    broadcastEvent(QJsonObject{{QStringLiteral("event"), QStringLiteral("history")},
                               {QStringLiteral("items"), items}});
}

QJsonObject KiviDaemon::usagePayload() const {
    const Kivi::PlanUsage &usage = m_usage;
    return QJsonObject{
        {QStringLiteral("loaded"), m_usageLoaded},
        {QStringLiteral("loading"), m_usageLoading},
        {QStringLiteral("error"), m_usageError},
        {QStringLiteral("valid"), usage.valid},
        {QStringLiteral("plan"), usage.planDisplay()},
        {QStringLiteral("weekly"), usage.weekly},
        {QStringLiteral("hasLimit"), usage.hasLimit},
        {QStringLiteral("words"), static_cast<double>(usage.words)},
        {QStringLiteral("limit"), static_cast<double>(usage.limit)},
        {QStringLiteral("fraction"), usage.fraction()},
        {QStringLiteral("high"), usage.isHigh()},
        {QStringLiteral("capped"), usage.isCapped()},
        {QStringLiteral("limitReached"), usage.limitReached()},
        {QStringLiteral("usageText"), usage.usageText()},
        {QStringLiteral("tooltip"), usage.tooltip()},
        {QStringLiteral("resetLine"), usage.resetLine()},
        {QStringLiteral("limitText"), usage.limitText()},
        {QStringLiteral("remainingText"), usage.remainingText()},
        {QStringLiteral("wordsBenefit"), usage.wordsBenefit()},
        {QStringLiteral("licenceActive"), usage.hasGrant && !usage.licenceText().isEmpty()},
        {QStringLiteral("licenceText"), usage.licenceText()},
        {QStringLiteral("licenceNote"), usage.licenceNote()},
        {QStringLiteral("grantOrgName"), usage.grantOrgName},
        {QStringLiteral("grantAppliesToSession"), usage.grantAppliesToSession},
        {QStringLiteral("periodEnd"), usage.periodEnd},
        {QStringLiteral("planExpiresAt"), usage.planExpiresAt},
        {QStringLiteral("allowed"), usage.allowed},
        {QStringLiteral("reason"), usage.reason},
    };
}

QJsonObject KiviDaemon::usageEvent() const {
    QJsonObject event = usagePayload();
    event.insert(QStringLiteral("event"), QStringLiteral("usage"));
    return event;
}

void KiviDaemon::broadcastUsage() {
    broadcastEvent(usageEvent());
}

void KiviDaemon::clearUsage() {
    ++m_usageGeneration;
    m_usage = Kivi::PlanUsage{};
    m_usageLoaded = false;
    m_usageLoading = false;
    m_usageError.clear();
    broadcastUsage();
}

namespace {
struct UsageFetchState {
    bool usageDone = false;
    bool usageOk = false;
    QJsonObject usage;
    QString usageError;
    bool entitlementDone = false;
    bool entitlementOk = false;
    QJsonObject entitlement;
};
} // namespace

void KiviDaemon::loadUsage(QLocalSocket *replySocket, QJsonValue replyId, bool retry) {
    QPointer<QLocalSocket> client(replySocket);
    const QJsonValue requestId = replyId;
    if (!m_auth || !m_auth->signedIn()) {
        if (client)
            reply(client.data(), requestId, false, QJsonObject(),
                  QStringLiteral("Sign in to view your plan and usage."));
        return;
    }
    const quint64 generation = ++m_usageGeneration;
    m_usageLoading = true;
    m_usageError.clear();
    broadcastUsage();

    auto state = std::make_shared<UsageFetchState>();
    std::function<void()> finish;
    finish = [this, generation, client, requestId, retry, state]() {
        if (generation != m_usageGeneration || !state->usageDone || !state->entitlementDone)
            return;
        m_usageLoading = false;
        if (state->usageOk) {
            Kivi::PlanUsage parsed = Kivi::parseUsage(state->usage);
            if (state->entitlementOk)
                parsed = Kivi::applyEntitlement(parsed, state->entitlement);
            m_usage = parsed;
            m_usageLoaded = true;
            m_usageError.clear();
        } else {
            m_usageError = state->usageError.isEmpty() ? QStringLiteral("Could not load usage.")
                                                       : state->usageError;
            if (!m_usageLoaded)
                m_usage = Kivi::PlanUsage{};
            if (retry) {
                QTimer::singleShot(Kivi::kTimings.account.usageRetry, this, [this, generation] {
                    if (generation == m_usageGeneration)
                        loadUsage(nullptr, QJsonValue(), false);
                });
            }
        }
        broadcastUsage();
        if (client)
            reply(client.data(), requestId, state->usageOk,
                  state->usageOk ? usagePayload() : QJsonObject(), m_usageError);
    };

    m_api->get(QStringLiteral("v1/usage"),
               [state, finish](bool ok, int, const QJsonObject &json, const QString &error) {
                   state->usageDone = true;
                   state->usageOk = ok;
                   state->usage = json;
                   state->usageError = error;
                   finish();
               });
    m_api->get(QStringLiteral("v1/billing/entitlement"),
               [state, finish](bool ok, int, const QJsonObject &json, const QString &) {
                   state->entitlementDone = true;
                   state->entitlementOk = ok;
                   state->entitlement = json;
                   finish();
               });
}

QJsonObject KiviDaemon::shortcutsEvent() const {
    return QJsonObject{
        {QStringLiteral("event"), QStringLiteral("shortcuts")},
        {QStringLiteral("shortcuts"), m_shortcuts},
        {QStringLiteral("activeCount"), m_shortcutActiveCount},
        {QStringLiteral("activeLimit"), m_shortcutActiveLimit},
        {QStringLiteral("loaded"), m_shortcutsLoaded},
        {QStringLiteral("loading"), m_shortcutsLoading},
        {QStringLiteral("error"), m_shortcutsError},
    };
}

void KiviDaemon::broadcastShortcuts() {
    broadcastEvent(shortcutsEvent());
}

void KiviDaemon::clearShortcuts() {
    applyAccountScope();
    if (m_history)
        broadcastHistory();
    ++m_shortcutsGeneration;
    m_shortcuts = QJsonArray();
    m_shortcutActiveCount = 0;
    m_shortcutActiveLimit = 0;
    m_shortcutsLoaded = false;
    m_shortcutsLoading = false;
    m_shortcutsError.clear();
    broadcastShortcuts();
    clearMemory();
    clearPrivacy();
    clearStyles();
    clearUsage();
    syncClipboard();
}

QJsonObject KiviDaemon::clipboardPayload() const {
    QString error = m_clipboardError;
    if (error.isEmpty() && m_clipboard)
        error = m_clipboard->persistenceError();
    return QJsonObject{
        {QStringLiteral("rows"), QJsonArray::fromVariantList(m_clipboard ? m_clipboard->rows() : QVariantList())},
        {QStringLiteral("count"), m_clipboard ? m_clipboard->count() : 0},
        {QStringLiteral("enabled"), m_settings.clipboardHistory && m_auth && m_auth->signedIn()},
        {QStringLiteral("owner"), m_clipboard ? m_clipboard->owner() : QString()},
        {QStringLiteral("error"), error},
        {QStringLiteral("loading"), false},
    };
}

QJsonObject KiviDaemon::clipboardEvent() const {
    QJsonObject event = clipboardPayload();
    event.insert(QStringLiteral("event"), QStringLiteral("clipboard"));
    return event;
}

void KiviDaemon::broadcastClipboard() {
    broadcastEvent(clipboardEvent());
}

void KiviDaemon::syncClipboard() {
    if (m_clipboard) {
        const bool signedIn = m_auth && m_auth->signedIn();
        m_clipboard->setIncognito(m_settings.incognito);
        m_clipboard->setOwner(signedIn ? m_auth->userId() : QString());
        m_clipboard->setEnabled(m_settings.clipboardHistory && signedIn);
    }
    const bool wantWatcher = m_settings.clipboardHistory && !m_settings.incognito && m_auth && m_auth->signedIn();
    if (wantWatcher)
        startClipboardWatcher();
    else
        stopClipboardWatcher();
    broadcastClipboard();
}

void KiviDaemon::startClipboardWatcher() {
    if (m_clipboardWatcher)
        return;
    m_clipboardError.clear();
    auto *process = new QProcess(this);
    m_clipboardWatcher = process;
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process != m_clipboardWatcher)
            return;
        if (error == QProcess::FailedToStart) {
            m_clipboardWatcher = nullptr;
            process->deleteLater();
            m_clipboardError = tr("Clipboard capture could not start. Install wl-clipboard to capture copies.");
            broadcastClipboard();
        }
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int, QProcess::ExitStatus) {
                if (process != m_clipboardWatcher)
                    return;
                m_clipboardWatcher = nullptr;
                process->deleteLater();
                m_clipboardError = tr("Clipboard capture stopped. Turn it off and on to retry.");
                broadcastClipboard();
            });
    process->start(QStringLiteral("wl-paste"),
                   {QStringLiteral("--type"), QStringLiteral("text"), QStringLiteral("--watch"),
                    QStringLiteral("timeout"), QStringLiteral("2s"), QCoreApplication::applicationFilePath(),
                    QStringLiteral("--clipboard-capture")});
}

void KiviDaemon::stopClipboardWatcher() {
    m_clipboardError.clear();
    QProcess *process = m_clipboardWatcher;
    if (!process)
        return;
    m_clipboardWatcher = nullptr;
    process->disconnect(this);
    process->terminate();
    if (!process->waitForFinished(Kivi::kTimings.desktop.clipboardWatcherStop)) {
        process->kill();
        process->waitForFinished(Kivi::kTimings.desktop.clipboardWatcherKill);
    }
    process->deleteLater();
}

void KiviDaemon::pruneClipboardSuppressed() const {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = m_clipboardSuppressed.begin(); it != m_clipboardSuppressed.end();) {
        if (it.value() <= now)
            it = m_clipboardSuppressed.erase(it);
        else
            ++it;
    }
}

void KiviDaemon::suppressClipboardText(const QString &text) {
    const QString key = clipboardSuppressionKey(text);
    if (key.isEmpty())
        return;
    pruneClipboardSuppressed();
    m_clipboardSuppressed.insert(key, QDateTime::currentMSecsSinceEpoch() + Kivi::kTimings.desktop.ownClipboardWrite);
}

bool KiviDaemon::clipboardSuppressed(const QString &text) const {
    const QString key = clipboardSuppressionKey(text);
    if (key.isEmpty())
        return false;
    pruneClipboardSuppressed();
    const auto it = m_clipboardSuppressed.constFind(key);
    return it != m_clipboardSuppressed.constEnd() && it.value() > QDateTime::currentMSecsSinceEpoch();
}

void KiviDaemon::recordKiviClipboard(const QString &text) {
    if (text.isEmpty() || m_settings.incognito || !m_settings.clipboardHistory || !m_auth || !m_auth->signedIn())
        return;
    if (m_clipboard)
        m_clipboard->recordText(text, QStringLiteral("kivi"));
}

QJsonObject KiviDaemon::memoryEvent() const {
    return QJsonObject{
        {QStringLiteral("event"), QStringLiteral("memory")},
        {QStringLiteral("forest"), m_memoryForest},
        {QStringLiteral("loaded"), m_memoryLoaded},
        {QStringLiteral("loading"), m_memoryLoading},
        {QStringLiteral("error"), m_memoryError},
    };
}

void KiviDaemon::broadcastMemory() {
    broadcastEvent(memoryEvent());
}

void KiviDaemon::clearMemory() {
    ++m_memoryGeneration;
    m_memoryForest = QJsonObject();
    m_memoryLoaded = false;
    m_memoryLoading = false;
    m_memoryError.clear();
    broadcastMemory();
}

void KiviDaemon::applyMemoryForest(const QJsonObject &forest) {
    m_memoryForest = forest;
    m_memoryLoaded = true;
    m_memoryLoading = false;
    m_memoryError.clear();
}

QJsonObject KiviDaemon::privacyEvent() const {
    return QJsonObject{
        {QStringLiteral("event"), QStringLiteral("privacy")},
        {QStringLiteral("state"), m_privacyState},
        {QStringLiteral("loaded"), m_privacyLoaded},
        {QStringLiteral("loading"), m_privacyLoading},
        {QStringLiteral("error"), m_privacyError},
        {QStringLiteral("localWarning"), m_privacyLocalWarning},
    };
}

void KiviDaemon::broadcastPrivacy() {
    broadcastEvent(privacyEvent());
}

void KiviDaemon::clearPrivacy() {
    ++m_privacyGeneration;
    m_privacyState = QJsonObject();
    m_privacyLoaded = false;
    m_privacyLoading = false;
    m_privacyError.clear();
    m_privacyLocalWarning.clear();
    broadcastPrivacy();
}

void KiviDaemon::applyAccountScope() {
    if (!m_history)
        return;
    if (m_auth && m_auth->signedIn() && !m_auth->userId().isEmpty()) {
        m_history->setOwner(m_auth->userId(), m_auth->orgId(), m_auth->workspaceId());
        m_history->claimUnclaimed(m_auth->userId(), m_auth->orgId(), m_auth->workspaceId());
    } else {
        m_history->setOwner(QString(), QString(), QString());
    }
}

void KiviDaemon::reconcileRetainedAudio() {
    if (!m_retainedAudio || !m_history)
        return;
    QHash<QString, QSet<QString>> existingByOwner;
    const QVariantList entries = m_retainedAudio->list();
    bool changed = false;
    for (const QVariant &value : entries) {
        const QJsonObject meta = QJsonObject::fromVariantMap(value.toMap());
        const QString owner = meta.value(QStringLiteral("ownerId")).toString();
        const QString takeId = meta.value(QStringLiteral("takeId")).toString();
        if (owner.isEmpty() || takeId.isEmpty())
            continue;
        auto it = existingByOwner.find(owner);
        if (it == existingByOwner.end()) {
            QSet<QString> ids;
            for (const QVariant &row : m_history->listForOwner(owner, 500))
                ids.insert(row.toMap().value(QStringLiteral("id")).toString());
            it = existingByOwner.insert(owner, ids);
        }
        if (it.value().contains(takeId))
            continue;
        const QString savedStatus = meta.value(QStringLiteral("status")).toString().toLower();
        if (savedStatus == QLatin1String("resolved"))
            continue;
        TakeRecord record;
        record.id = takeId;
        record.createdAt = QDateTime::fromString(meta.value(QStringLiteral("createdAt")).toString(),
                                                 Qt::ISODateWithMs);
        if (!record.createdAt.isValid())
            record.createdAt = QDateTime::fromString(meta.value(QStringLiteral("createdAt")).toString(),
                                                     Qt::ISODate);
        record.mode = meta.value(QStringLiteral("mode")).toString(QStringLiteral("dictate"));
        record.status = (savedStatus == QLatin1String("rawonly") || savedStatus == QLatin1String("suspect"))
                            ? QStringLiteral("rawOnly")
                            : QStringLiteral("failed");
        record.rawText = meta.value(QStringLiteral("rawText")).toString();
        record.appName = meta.value(QStringLiteral("appName")).toString();
        record.appClass = meta.value(QStringLiteral("appClass")).toString();
        record.languageHint = meta.value(QStringLiteral("languageHint")).toString();
        record.stylePreset = meta.value(QStringLiteral("stylePreset")).toString();
        record.durationMs = static_cast<qint64>(meta.value(QStringLiteral("durationMs")).toDouble(0));
        record.error = meta.value(QStringLiteral("error")).toString();
        record.ownerId = owner;
        record.orgId = meta.value(QStringLiteral("orgId")).toString();
        record.workspaceId = meta.value(QStringLiteral("workspaceId")).toString();
        if (m_history->add(record)) {
            it.value().insert(takeId);
            changed = true;
        }
    }
    if (changed)
        broadcastHistory();
}

bool KiviDaemon::purgeCompletedDeletion(const DeletionPurge &purge) {
    if (!m_deletion || !m_history || purge.owner.isEmpty() || purge.id.isEmpty()
        || !purge.beforeUtc.isValid())
        return false;
    bool ok = true;
    if (!m_deletion->markWipeOwed(purge.owner, purge.id))
        ok = false;
    if (!m_history->purgeOwnerBefore(purge.owner, purge.beforeUtc, purge.orgId, purge.workspaceId,
                                     purge.accountWide))
        ok = false;
    if (m_retainedAudio
        && m_retainedAudio->purgeBefore(purge.owner, purge.beforeUtc,
                                        purge.accountWide ? QString() : purge.orgId,
                                        purge.accountWide ? QString() : purge.workspaceId) < 0)
        ok = false;
    const bool signedInOwner = m_auth && m_auth->signedIn() && m_auth->userId() == purge.owner;
    if (purge.accountWide) {
        if (m_clipboard && !m_clipboard->purgeOwnerBefore(purge.owner, purge.beforeUtc))
            ok = false;
        if (signedInOwner) {
            clearMemory();
            clearStyles();
            clearUsage();
        }
    }
    if (signedInOwner)
        dropDeletedTakeState(purge);
    if (ok) {
        if (!m_deletion->finishPurge(purge.owner, purge.id)
            || !m_deletion->clearWipeOwed(purge.owner, purge.id))
            ok = false;
    }
    if (ok) {
        if (m_deletion->owedPurges().isEmpty())
            m_privacyLocalWarning.clear();
    } else {
        m_privacyLocalWarning = tr("Your dictation data was deleted, but Kivi couldn't remove all of it from this PC. Kivi will retry at the next start or sign-in.");
    }
    broadcastHistory();
    broadcastClipboard();
    broadcastPrivacy();
    return ok;
}

void KiviDaemon::dropDeletedTakeState(const DeletionPurge &purge) {
    const auto kept = [this](const QString &takeId) {
        return m_history->contains(takeId) || (m_retainedAudio && m_retainedAudio->contains(takeId));
    };
    if (!m_retryCurrentId.isEmpty() && !kept(m_retryCurrentId))
        abandonRetry();
    if (!purge.accountWide && (purge.orgId != m_auth->orgId() || purge.workspaceId != m_auth->workspaceId()))
        return;
    const bool textCovered = !m_lastTextAt.isValid() || m_lastTextAt < purge.beforeUtc;
    if (textCovered) {
        m_lastText.clear();
        m_lastRaw.clear();
    }
    if (!m_session && !m_starting && !m_editPending && (textCovered || m_lastTakeRetryable)
        && !kept(m_currentTakeId)) {
        m_currentTakeId.clear();
        m_lastTakeStatus.clear();
        m_lastTakeRetryable = false;
        m_outputWarning.clear();
    }
    broadcastState();
}

bool KiviDaemon::retryOwedPurges() {
    if (!m_deletion)
        return false;
    bool all = true;
    const QList<DeletionPurge> owed = m_deletion->owedPurges();
    for (const DeletionPurge &purge : owed) {
        if (!purgeCompletedDeletion(purge))
            all = false;
    }
    return all;
}

void KiviDaemon::applyPrivacyRemote(const QJsonObject &remote, bool orgRoleKnown, bool orgCanEdit,
                                    const QString &orgName) {
    Kivi::OrgRoleInfo role;
    role.known = orgRoleKnown;
    role.canEdit = orgCanEdit;
    role.orgName = orgName;
    m_privacyState = Kivi::normalizePrivacyState(remote, role);
    m_privacyLoaded = true;
    const QJsonObject completed =
        m_privacyState.value(QStringLiteral("latestCompletedDeletion")).toObject();
    const QString completedId = completed.value(QStringLiteral("id")).toString();
    if (completedId.isEmpty())
        return;
    if (!m_auth || !m_auth->signedIn() || m_auth->userId().isEmpty()) {
        m_privacyLocalWarning = tr("A deletion receipt arrived without a signed-in account, so local data was kept.");
        return;
    }
    const QString completedUser = completed.value(QStringLiteral("userId")).toString();
    if (!completedUser.isEmpty() && completedUser != m_auth->userId()) {
        m_privacyLocalWarning = tr("A deletion receipt didn't match this account, so local data was kept.");
        return;
    }
    QDateTime completedAt;
    if (!DeletionLedger::parseUtcStrict(completed.value(QStringLiteral("completedAt")).toString(),
                                        &completedAt)) {
        m_privacyLocalWarning = tr("A deletion receipt had an invalid timestamp, so local data was kept.");
        return;
    }
    const QString orgId = completed.value(QStringLiteral("orgId")).toString();
    const QString workspaceId = completed.value(QStringLiteral("workspaceId")).toString();
    DeletionPurge accepted;
    if (!m_deletion
        || !m_deletion->applyCompleted(m_auth->userId(), completedId, completedAt, orgId, workspaceId,
                                       &accepted)) {
        m_privacyLocalWarning = tr("Kivi couldn't verify the completed deletion on this PC, so history was kept.");
        return;
    }
    if (!accepted.id.isEmpty())
        purgeCompletedDeletion(accepted);
}

quint64 KiviDaemon::beginPrivacyMutation() {
    const quint64 generation = ++m_privacyGeneration;
    m_privacyLoading = true;
    m_privacyError.clear();
    broadcastPrivacy();
    return generation;
}

void KiviDaemon::loadPrivacy(QLocalSocket *replySocket, QJsonValue replyId) {
    QPointer<QLocalSocket> client(replySocket);
    const QJsonValue id = replyId;
    const quint64 generation = ++m_privacyGeneration;
    m_privacyLoading = true;
    m_privacyError.clear();
    broadcastPrivacy();
    m_api->get(QStringLiteral("v1/privacy-settings"),
               [this, client, id, generation](bool ok, int, const QJsonObject &remote, const QString &error) {
                   if (generation != m_privacyGeneration)
                       return;
                   if (!ok) {
                       m_privacyLoading = false;
                       m_privacyError = Kivi::privacyErrorText(error);
                       broadcastPrivacy();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_privacyError);
                       return;
                   }
                   const QString preferredOrgId =
                       remote.value(QStringLiteral("org_policy")).toObject().value(QStringLiteral("org_id")).toString();
                   m_api->getDocument(
                       Kivi::kEndpoints.auth + QStringLiteral("api/v2/me/orgs-with-workspaces"),
                       [this, client, id, remote, preferredOrgId, generation](
                           bool orgOk, int, const QJsonDocument &document, const QString &) {
                           if (generation != m_privacyGeneration)
                               return;
                           Kivi::OrgRoleInfo role;
                           if (orgOk)
                               role = Kivi::orgRoleFromOrganizations(document, preferredOrgId);
                           applyPrivacyRemote(remote, role.known, role.canEdit, role.orgName);
                           m_privacyLoading = false;
                           m_privacyError.clear();
                           broadcastPrivacy();
                           if (client)
                               reply(client.data(), id, true, remote);
                       });
               });
}

void KiviDaemon::savePrivacyRetention(bool enabled, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginPrivacyMutation();
    m_api->put(QStringLiteral("v1/privacy-settings"), Kivi::buildRetentionSettingsRequest(enabled),
               [this, client, id, generation](bool ok, int, const QJsonObject &remote, const QString &error) {
                   if (generation != m_privacyGeneration)
                       return;
                   m_privacyLoading = false;
                   if (!ok) {
                       m_privacyError = Kivi::privacyErrorText(error);
                       broadcastPrivacy();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_privacyError);
                       return;
                   }
                   const bool roleKnown = m_privacyState.value(QStringLiteral("orgRoleKnown")).toBool(false);
                   const bool canEdit = m_privacyState.value(QStringLiteral("orgCanEdit")).toBool(false);
                   const QString orgName = m_privacyState.value(QStringLiteral("orgName")).toString();
                   applyPrivacyRemote(remote, roleKnown, canEdit, orgName);
                   m_privacyError.clear();
                   broadcastPrivacy();
                   if (client)
                       reply(client.data(), id, true, remote);
               });
}

void KiviDaemon::changePrivacyDeletion(bool schedule, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginPrivacyMutation();
    const QString owner = m_auth ? m_auth->userId() : QString();
    if (owner.isEmpty() || !m_deletion || !m_deletion->recordPreflight(owner)) {
        m_privacyLoading = false;
        m_privacyError = tr("Your change wasn't sent because this PC couldn't record it. History was kept. Try again.");
        broadcastPrivacy();
        if (client)
            reply(client.data(), id, false, QJsonObject(), m_privacyError);
        return;
    }
    auto done = [this, client, id, schedule, generation, owner](bool ok, int, const QJsonObject &json,
                                                               const QString &error) {
        if (generation != m_privacyGeneration)
            return;
        m_privacyLoading = false;
        if (!ok) {
            m_privacyError = Kivi::privacyErrorText(error);
            broadcastPrivacy();
            if (client)
                reply(client.data(), id, false, QJsonObject(), m_privacyError);
            return;
        }
        const QJsonObject request = Kivi::normalizeDeletionRequest(json);
        const QString expectedStatus = schedule ? QStringLiteral("pending") : QStringLiteral("cancelled");
        const QString responseUser = request.value(QStringLiteral("userId")).toString();
        const bool userMatches = responseUser.isEmpty() || responseUser == owner;
        if (request.value(QStringLiteral("id")).toString().isEmpty()
            || request.value(QStringLiteral("status")).toString() != expectedStatus
            || !userMatches) {
            m_privacyError = tr("Kivi did not confirm the deletion request.");
            broadcastPrivacy();
            if (client)
                reply(client.data(), id, false, QJsonObject(), m_privacyError);
            return;
        }
        QDateTime purgeAt;
        const QString orgId = request.value(QStringLiteral("orgId")).toString();
        const QString workspaceId = request.value(QStringLiteral("workspaceId")).toString();
        bool recorded = false;
        if (schedule) {
            if (!DeletionLedger::parseUtcStrict(request.value(QStringLiteral("purgeAt")).toString(),
                                                &purgeAt)) {
                m_privacyError = tr("Kivi did not confirm when the deletion will run.");
                broadcastPrivacy();
                if (client)
                    reply(client.data(), id, false, QJsonObject(), m_privacyError);
                return;
            }
            recorded = m_deletion->recordScheduled(owner, request.value(QStringLiteral("id")).toString(),
                                                   purgeAt, orgId, workspaceId);
        } else {
            recorded = m_deletion->recordCancelled(owner);
        }
        if (!recorded) {
            m_privacyError = tr("The server saved your change, but this PC couldn't record it. History was kept. Refresh to try again.");
            broadcastPrivacy();
            if (client)
                reply(client.data(), id, false, QJsonObject(), m_privacyError);
            return;
        }
        QJsonObject next = m_privacyState;
        next.insert(QStringLiteral("pendingDeletion"),
                    schedule ? QJsonValue(request) : QJsonValue(QJsonValue::Null));
        m_privacyState = next;
        m_privacyLoaded = true;
        m_privacyError.clear();
        broadcastPrivacy();
        if (client)
            reply(client.data(), id, true, json);
    };
    if (schedule)
        m_api->post(QStringLiteral("v1/privacy-settings/deletion-request"), QJsonObject(), done);
    else
        m_api->del(QStringLiteral("v1/privacy-settings/deletion-request"), done);
}

QJsonObject KiviDaemon::stylesEvent() const {
    return QJsonObject{
        {QStringLiteral("event"), QStringLiteral("styles")},
        {QStringLiteral("snapshot"), m_stylesSnapshot},
        {QStringLiteral("loaded"), m_stylesLoaded},
        {QStringLiteral("loading"), m_stylesLoading},
        {QStringLiteral("error"), m_stylesError},
        {QStringLiteral("undoResetBundleId"), m_stylesUndoResetBundleId},
        {QStringLiteral("undoResetAvailable"), m_stylesUndoResetAvailable},
    };
}

void KiviDaemon::broadcastStyles() {
    broadcastEvent(stylesEvent());
}

void KiviDaemon::clearStyles() {
    ++m_stylesGeneration;
    m_stylesSnapshot = QJsonObject();
    m_stylesLoaded = false;
    m_stylesLoading = false;
    m_stylesError.clear();
    m_stylesUndoResetBundleId.clear();
    m_stylesUndoResetAvailable = false;
    broadcastStyles();
}

quint64 KiviDaemon::beginStylesMutation() {
    const quint64 generation = ++m_stylesGeneration;
    m_stylesLoading = true;
    m_stylesError.clear();
    broadcastStyles();
    return generation;
}

void KiviDaemon::loadStyles(QLocalSocket *replySocket, QJsonValue replyId, bool preserveError) {
    QPointer<QLocalSocket> client(replySocket);
    const QJsonValue id = replyId;
    const quint64 generation = ++m_stylesGeneration;
    m_stylesLoading = true;
    if (!preserveError)
        m_stylesError.clear();
    broadcastStyles();
    m_api->get(QStringLiteral("v2/persona-styles"),
               [this, client, id, generation](bool ok, int, const QJsonObject &snapshot, const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   m_stylesLoading = false;
                   if (ok) {
                       m_stylesSnapshot = snapshot;
                       m_stylesLoaded = true;
                       m_stylesError.clear();
                       m_stylesUndoResetBundleId.clear();
                       m_stylesUndoResetAvailable = false;
                   } else {
                       m_stylesError = error.isEmpty() ? tr("Kivi could not load your styles.") : error;
                   }
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, ok, ok ? snapshot : QJsonObject(), m_stylesError);
               });
}

void KiviDaemon::saveStyleRomanize(bool enabled, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->put(QStringLiteral("v2/persona-styles/script"), Kivi::buildStyleRomanizeRequest(enabled),
               [this, client, id, enabled, generation](bool ok, int, const QJsonObject &json,
                                                       const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   m_stylesLoading = false;
                   if (!ok) {
                       m_stylesError = error.isEmpty() ? tr("Kivi could not save your script choice.") : error;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_stylesError);
                       return;
                   }
                   const bool value = json.value(QStringLiteral("romanize")).isBool()
                                          ? json.value(QStringLiteral("romanize")).toBool()
                                          : enabled;
                   m_stylesSnapshot = Kivi::applyStyleRomanize(m_stylesSnapshot, value);
                   m_stylesLoaded = true;
                   m_stylesError.clear();
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, true, json);
               });
}

void KiviDaemon::saveStylePersonaCard(const QString &slug, const QString &card, QLocalSocket *socket,
                                      const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    const QString path = QStringLiteral("v2/persona-styles/personas/")
                         + QString::fromLatin1(QUrl::toPercentEncoding(slug));
    m_api->patch(path, Kivi::buildStyleCardRequest(card),
                 [this, client, id, slug, card, generation](bool ok, int, const QJsonObject &response,
                                                             const QString &error) {
                     if (generation != m_stylesGeneration)
                         return;
                     m_stylesLoading = false;
                     if (!ok) {
                         m_stylesError = error.isEmpty() ? tr("Kivi could not save this style.") : error;
                         broadcastStyles();
                         if (client)
                             reply(client.data(), id, false, QJsonObject(), m_stylesError);
                         return;
                     }
                     QJsonObject merged = response;
                     const bool directCard = merged.contains(QStringLiteral("active_card"));
                     const bool wrappedCard =
                         merged.value(QStringLiteral("persona")).toObject().contains(QStringLiteral("active_card"));
                     if (!directCard && !wrappedCard)
                         merged.insert(QStringLiteral("active_card"), Kivi::normalizeStyleCard(card));
                     m_stylesSnapshot = Kivi::applyStylePersonaResponse(m_stylesSnapshot, slug, merged);
                     m_stylesLoaded = true;
                     m_stylesError.clear();
                     broadcastStyles();
                     if (client)
                         reply(client.data(), id, true, response);
                 });
}

void KiviDaemon::saveStyleAppAssignment(const QString &bundleId, const QString &targetPersonaSlug,
                                        const QString &expectedPersonaSlug, QLocalSocket *socket,
                                        const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->put(QStringLiteral("v2/persona-styles/apps/assignment"),
               Kivi::buildStyleAppAssignmentRequest(bundleId, targetPersonaSlug, expectedPersonaSlug),
               [this, client, id, bundleId, targetPersonaSlug, generation](
                   bool ok, int status, const QJsonObject &response, const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   m_stylesLoading = false;
                   if (!ok) {
                        if (status == 409 || error.contains(QStringLiteral("app_assignment_changed"))) {
                            const QString conflict =
                                tr("This app's style changed on another device, so Kivi refreshed it. Try again.");
                            m_stylesError = conflict;
                            broadcastStyles();
                            if (client)
                                reply(client.data(), id, false, QJsonObject(), conflict);
                            loadStyles(nullptr, QJsonValue(), true);
                            return;
                        }
                       m_stylesError = error.isEmpty() ? tr("Kivi could not reassign this app.") : error;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_stylesError);
                       return;
                   }
                   m_stylesSnapshot = Kivi::applyStyleAppAssignment(m_stylesSnapshot, response, bundleId,
                                                                    targetPersonaSlug);
                   m_stylesLoaded = true;
                   m_stylesError.clear();
                   if (m_stylesUndoResetBundleId.compare(bundleId, Qt::CaseInsensitive) == 0) {
                       m_stylesUndoResetBundleId.clear();
                       m_stylesUndoResetAvailable = false;
                   }
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, true, response);
               });
}

void KiviDaemon::saveStyleAppTone(const QString &bundleId, const QString &personaSlug, const QString &card,
                                  QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->put(QStringLiteral("v2/persona-styles/app"),
               Kivi::buildStyleAppOverrideRequest(bundleId, personaSlug, card),
               [this, client, id, bundleId, personaSlug, card, generation](
                   bool ok, int status, const QJsonObject &response, const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   m_stylesLoading = false;
                   if (!ok) {
                       if (status == 409 || error.contains(QStringLiteral("app_assignment_changed"))
                           || error.contains(QStringLiteral("rules_changed"))) {
                           const QString conflict =
                               tr("This app's style changed on another device, so Kivi refreshed it. Try again.");
                           m_stylesError = conflict;
                           broadcastStyles();
                           if (client)
                               reply(client.data(), id, false, QJsonObject(), conflict);
                           loadStyles(nullptr, QJsonValue(), true);
                           return;
                       }
                       m_stylesError = error.isEmpty() ? tr("Kivi could not save this app's tone.") : error;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_stylesError);
                       return;
                   }
                   const bool saved = !response.contains(QStringLiteral("saved"))
                                      || response.value(QStringLiteral("saved")).toBool(true);
                   const bool pageNull = response.contains(QStringLiteral("page"))
                                         && response.value(QStringLiteral("page")).isNull();
                   if (!saved) {
                       const QString failure = tr("Kivi could not save this app's tone.");
                       m_stylesError = failure;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), failure);
                       loadStyles(nullptr, QJsonValue(), true);
                       return;
                   }
                   if (pageNull) {
                       m_stylesError.clear();
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, true, response);
                       loadStyles(nullptr);
                       return;
                   }
                   m_stylesSnapshot =
                       Kivi::applyStyleAppOverride(m_stylesSnapshot, response, bundleId, personaSlug, card);
                   m_stylesLoaded = true;
                   m_stylesError.clear();
                   if (m_stylesUndoResetBundleId.compare(bundleId, Qt::CaseInsensitive) == 0) {
                       m_stylesUndoResetBundleId.clear();
                       m_stylesUndoResetAvailable = false;
                   }
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, true, response);
               });
}

void KiviDaemon::saveStyleAppReset(const QString &bundleId, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->del(Kivi::styleAppResetPath(bundleId),
               [this, client, id, bundleId, generation](bool ok, int status, const QJsonObject &response,
                                                        const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   m_stylesLoading = false;
                   if (!ok) {
                       if (status == 409 || error.contains(QStringLiteral("app_assignment_changed"))) {
                           const QString conflict =
                               tr("This app's style changed on another device, so Kivi refreshed it. Try again.");
                           m_stylesError = conflict;
                           broadcastStyles();
                           if (client)
                               reply(client.data(), id, false, QJsonObject(), conflict);
                           loadStyles(nullptr, QJsonValue(), true);
                           return;
                       }
                       m_stylesError = error.isEmpty() ? tr("Kivi could not reset this app.") : error;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_stylesError);
                       return;
                   }
                   const bool undoAvailable = response.value(QStringLiteral("undo_available")).toBool(false);
                   m_stylesSnapshot = Kivi::applyStyleAppReset(m_stylesSnapshot, bundleId);
                   m_stylesLoaded = true;
                   m_stylesError.clear();
                   m_stylesUndoResetBundleId = bundleId;
                   m_stylesUndoResetAvailable = undoAvailable;
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, true, response);
               });
}

void KiviDaemon::saveStyleAppUndoReset(const QString &bundleId, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->post(QStringLiteral("v2/persona-styles/app/undo-reset"),
                Kivi::buildStyleAppUndoResetRequest(bundleId),
                [this, client, id, bundleId, generation](bool ok, int status, const QJsonObject &response,
                                                         const QString &error) {
                    if (generation != m_stylesGeneration)
                        return;
                    m_stylesLoading = false;
                    if (!ok) {
                        const bool expired = status == 410 || error.contains(QStringLiteral("undo_expired"))
                                             || error.contains(QStringLiteral("expired"));
                        const QString message = expired ? tr("This reset can no longer be undone.")
                                                        : (error.isEmpty()
                                                               ? tr("Kivi could not undo this reset.")
                                                               : error);
                        m_stylesError = message;
                        if (expired) {
                            m_stylesUndoResetBundleId.clear();
                            m_stylesUndoResetAvailable = false;
                        }
                        broadcastStyles();
                        if (client)
                            reply(client.data(), id, false, QJsonObject(), message);
                        if (expired)
                            loadStyles(nullptr, QJsonValue(), true);
                        return;
                    }
                    const QJsonObject appResponse = response.value(QStringLiteral("app")).isObject()
                                                        ? response.value(QStringLiteral("app")).toObject()
                                                        : response;
                    const bool pageNull = response.contains(QStringLiteral("page"))
                                          && response.value(QStringLiteral("page")).isNull();
                    const bool hasAppFields = appResponse.contains(QStringLiteral("override"))
                                              || appResponse.contains(QStringLiteral("rules"))
                                              || appResponse.contains(QStringLiteral("persona_slug"))
                                              || appResponse.contains(QStringLiteral("bundle_id"))
                                              || appResponse.contains(QStringLiteral("excluded_rule_ids"))
                                              || appResponse.contains(QStringLiteral("placement"));
                    m_stylesError.clear();
                    m_stylesUndoResetBundleId.clear();
                    m_stylesUndoResetAvailable = false;
                    if (pageNull || !hasAppFields) {
                        broadcastStyles();
                        if (client)
                            reply(client.data(), id, true, response);
                        loadStyles(nullptr);
                        return;
                    }
                    m_stylesSnapshot = Kivi::applyStyleAppOverride(m_stylesSnapshot, appResponse, bundleId);
                    m_stylesLoaded = true;
                    broadcastStyles();
                    if (client)
                        reply(client.data(), id, true, response);
                });
}

void KiviDaemon::saveStyleAppApplyToStyle(const QString &bundleId, QLocalSocket *socket,
                                          const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    m_api->post(QStringLiteral("v2/persona-styles/app/apply-to-style"),
                Kivi::buildStyleAppApplyToStyleRequest(bundleId),
                [this, client, id, bundleId, generation](bool ok, int status, const QJsonObject &response,
                                                         const QString &error) {
                    if (generation != m_stylesGeneration)
                        return;
                    m_stylesLoading = false;
                    if (!ok) {
                        if (status == 409 || error.contains(QStringLiteral("app_assignment_changed"))) {
                            const QString conflict =
                                tr("This app's style changed on another device, so Kivi refreshed it. Try again.");
                            m_stylesError = conflict;
                            broadcastStyles();
                            if (client)
                                reply(client.data(), id, false, QJsonObject(), conflict);
                            loadStyles(nullptr, QJsonValue(), true);
                            return;
                        }
                        m_stylesError = error.isEmpty()
                                            ? tr("Kivi could not use this app's style across its persona.")
                                            : error;
                        broadcastStyles();
                        if (client)
                            reply(client.data(), id, false, QJsonObject(), m_stylesError);
                        return;
                    }
                    m_stylesError.clear();
                    if (m_stylesUndoResetBundleId.compare(bundleId, Qt::CaseInsensitive) == 0) {
                        m_stylesUndoResetBundleId.clear();
                        m_stylesUndoResetAvailable = false;
                    }
                    if (client)
                        reply(client.data(), id, true, response);
                    loadStyles(nullptr);
                });
}

void KiviDaemon::saveStyleRules(const QJsonArray &rules, int baseRevision, bool includeRevision,
                                const QString &scope, const QString &personaSlug, const QString &bundleId,
                                const QJsonValue &excludedRuleIds, QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginStylesMutation();
    const QString normalizedScope = Kivi::normalizeStyleRuleScope(scope);
    m_api->put(QStringLiteral("v2/persona-styles/rules"),
               Kivi::buildStyleRulesRequest(rules, baseRevision, includeRevision, normalizedScope, personaSlug,
                                            bundleId, excludedRuleIds),
               [this, client, id, rules, baseRevision, normalizedScope, personaSlug, bundleId, excludedRuleIds,
                generation](bool ok, int status, const QJsonObject &response, const QString &error) {
                   if (generation != m_stylesGeneration)
                       return;
                   if (!ok) {
                       m_stylesLoading = false;
                       if (status == 409 || error.contains(QStringLiteral("rules_changed"))
                           || error.contains(QStringLiteral("app_assignment_changed"))) {
                           const bool assignment =
                               error.contains(QStringLiteral("app_assignment_changed"))
                               && !error.contains(QStringLiteral("rules_changed"));
                           const QString conflict =
                               assignment
                                   ? tr("This app's style changed on another device, so Kivi refreshed it. Try again.")
                                   : tr("These rules changed on another device, so Kivi refreshed them. Try again.");
                           m_stylesError = conflict;
                           const bool hasRules = response.value(QStringLiteral("rules")).isArray()
                                                 && response.contains(QStringLiteral("rules_revision"));
                           if (hasRules) {
                               m_stylesSnapshot = Kivi::applyStyleRulesResponse(
                                   m_stylesSnapshot, response, rules, baseRevision, normalizedScope, personaSlug,
                                   bundleId, excludedRuleIds);
                           }
                           broadcastStyles();
                           if (client)
                               reply(client.data(), id, false, QJsonObject(), conflict);
                           if (!hasRules)
                               loadStyles(nullptr, QJsonValue(), true);
                           return;
                       }
                       m_stylesError = error.isEmpty() ? tr("Kivi could not save these rules.") : error;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_stylesError);
                       return;
                   }
                   const bool saved = !response.contains(QStringLiteral("saved"))
                                      || response.value(QStringLiteral("saved")).toBool(true);
                   const bool canonical = saved && response.value(QStringLiteral("rules")).isArray()
                                          && response.contains(QStringLiteral("rules_revision"));
                   if (!canonical) {
                       const QString failure = tr("Kivi could not save these rules.");
                       m_stylesLoading = false;
                       m_stylesError = failure;
                       broadcastStyles();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), failure);
                       loadStyles(nullptr, QJsonValue(), true);
                       return;
                   }
                   m_stylesLoading = false;
                   m_stylesSnapshot = Kivi::applyStyleRulesResponse(
                       m_stylesSnapshot, response, rules, baseRevision, normalizedScope, personaSlug, bundleId,
                       excludedRuleIds);
                   m_stylesLoaded = true;
                   m_stylesError.clear();
                   broadcastStyles();
                   if (client)
                       reply(client.data(), id, true, response);
               });
}

void KiviDaemon::savePrivacyOrgPolicy(bool changeZdr, bool enforceZdr, bool changePrivacyMode, bool privacyMode,
                                     QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const quint64 generation = beginPrivacyMutation();
    const QJsonObject body = Kivi::buildOrgPolicyRequest(
        changeZdr ? std::optional<bool>(enforceZdr) : std::nullopt,
        changePrivacyMode ? std::optional<bool>(privacyMode) : std::nullopt);
    m_api->put(QStringLiteral("v1/org/privacy-policy"), body,
               [this, client, id, generation](bool ok, int, const QJsonObject &policy, const QString &error) {
                   if (generation != m_privacyGeneration)
                       return;
                   m_privacyLoading = false;
                   if (!ok) {
                       m_privacyError = Kivi::privacyErrorText(error);
                       broadcastPrivacy();
                       if (client)
                           reply(client.data(), id, false, QJsonObject(), m_privacyError);
                       return;
                   }
                   m_privacyState = Kivi::applyOrgPolicyUpdate(m_privacyState, policy);
                   m_privacyLoaded = true;
                   m_privacyError.clear();
                   broadcastPrivacy();
                   if (client)
                       reply(client.data(), id, true, policy);
               });
}

void KiviDaemon::loadMemory(QLocalSocket *replySocket, QJsonValue replyId) {
    QPointer<QLocalSocket> client(replySocket);
    const QJsonValue id = replyId;
    const quint64 generation = m_memoryGeneration;
    m_memoryLoading = true;
    m_memoryError.clear();
    broadcastMemory();
    m_api->get(QStringLiteral("v1/memory-forest?dictionary_metadata=1"),
               [this, client, id, generation](bool ok, int, const QJsonObject &json, const QString &error) {
                   if (generation != m_memoryGeneration)
                       return;
                   m_memoryLoading = false;
                   if (ok)
                       applyMemoryForest(json);
                   else
                       m_memoryError = error;
                   broadcastMemory();
                   if (client)
                       reply(client.data(), id, ok, ok ? json : QJsonObject(), error);
               });
}

void KiviDaemon::runMemoryMutation(const QByteArray &method, const QString &path, const QJsonObject &body,
                                   QLocalSocket *socket, const QJsonValue &id) {
    QPointer<QLocalSocket> client(socket);
    const QJsonValue requestId = id;
    const quint64 generation = m_memoryGeneration;
    m_memoryLoading = true;
    m_memoryError.clear();
    broadcastMemory();
    auto done = [this, client, requestId, generation](bool ok, int, const QJsonObject &json, const QString &error) {
        if (generation != m_memoryGeneration)
            return;
        m_memoryLoading = false;
        if (ok)
            applyMemoryForest(json);
        else
            m_memoryError = error;
        broadcastMemory();
        if (client)
            reply(client.data(), requestId, ok, ok ? json : QJsonObject(), error);
    };
    if (method == "POST")
        m_api->post(path, body, done);
    else if (method == "PATCH")
        m_api->patch(path, body, done);
    else if (method == "PUT")
        m_api->put(path, body, done);
    else
        m_api->del(path, done);
}

void KiviDaemon::applyShortcutsPage(const QJsonObject &page) {
    m_shortcuts = page.value(QStringLiteral("shortcuts")).toArray();
    m_shortcutActiveCount = page.value(QStringLiteral("active_count")).toInt(m_shortcuts.size());
    m_shortcutActiveLimit = page.value(QStringLiteral("active_limit")).toInt(0);
    m_shortcutsLoaded = true;
    m_shortcutsLoading = false;
    m_shortcutsError.clear();
}

void KiviDaemon::loadShortcuts(QLocalSocket *replySocket, QJsonValue replyId) {
    QPointer<QLocalSocket> client(replySocket);
    const QJsonValue id = replyId;
    const quint64 generation = m_shortcutsGeneration;
    m_shortcutsLoading = true;
    m_shortcutsError.clear();
    broadcastShortcuts();
    m_api->get(QStringLiteral("v1/spoken-shortcuts?limit=100"),
               [this, client, id, generation](bool ok, int, const QJsonObject &json, const QString &error) {
                   if (generation != m_shortcutsGeneration)
                       return;
                   m_shortcutsLoading = false;
                   if (ok)
                       applyShortcutsPage(json);
                   else
                       m_shortcutsError = error;
                   broadcastShortcuts();
                   if (client)
                       reply(client.data(), id, ok, ok ? json : QJsonObject(), error);
               });
}

void KiviDaemon::reply(QLocalSocket *socket, const QJsonValue &id, bool ok, const QJsonObject &result,
                       const QString &error) {
    QJsonObject object{{QStringLiteral("ok"), ok}};
    if (!id.isUndefined() && !id.isNull())
        object.insert(QStringLiteral("id"), id);
    if (ok)
        object.insert(QStringLiteral("result"), result);
    else
        object.insert(QStringLiteral("error"), error.isEmpty() ? QStringLiteral("Request failed.") : error);
    sendEvent(socket, object);
}

void KiviDaemon::handleRequest(QLocalSocket *socket, const QJsonObject &request) {
    const QString command = request.value(QStringLiteral("command")).toString();
    const QJsonValue id = request.value(request.contains(QStringLiteral("requestId")) ? QStringLiteral("requestId")
                                                                                     : QStringLiteral("id"));

    if (command == QLatin1String("usage_get")) {
        loadUsage(socket, id, request.value(QStringLiteral("retry")).toBool(false));
    } else if (command == QLatin1String("status")) {
        reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("history_list")) {
        const int limit = request.value(QStringLiteral("limit")).toInt(100);
        const QString query = request.value(QStringLiteral("query")).toString();
        reply(socket, id, true, QJsonObject{{QStringLiteral("items"), historyItems(limit, query)}});
    } else if (command == QLatin1String("history_delete")) {
        const QString takeId = request.value(QStringLiteral("id")).toString();
        if (m_retainedAudio && !takeId.isEmpty())
            m_retainedAudio->remove(takeId);
        m_history->remove(takeId);
        m_retryQueue.removeAll(takeId);
        if (!takeId.isEmpty() && takeId == m_retryCurrentId)
            abandonRetry();
        if (takeId == m_currentTakeId) {
            m_lastTakeRetryable = false;
            broadcastState();
        }
        reply(socket, id, true, QJsonObject());
        broadcastHistory();
    } else if (command == QLatin1String("history_clear")) {
        m_history->clear();
        if (m_retainedAudio) {
            const QString owner = m_auth && m_auth->signedIn() ? m_auth->userId() : QString();
            m_retainedAudio->clearOwner(owner);
        }
        m_retryQueue.clear();
        if (!m_retryCurrentId.isEmpty())
            abandonRetry();
        m_lastTakeRetryable = false;
        reply(socket, id, true, QJsonObject());
        broadcastState();
        broadcastHistory();
    } else if (command == QLatin1String("take_retry")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), tr("Sign in to retry a failed dictation."));
            return;
        }
        if (m_starting || (m_session && m_session->isActive()) || m_retryApiActive
            || !m_retryCurrentId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("Another recording or retry is already running."));
            return;
        }
        QString error;
        const QString takeId = request.value(QStringLiteral("id")).toString();
        if (!takeId.isEmpty() && beginRetryForTake(takeId, &error)) {
            reply(socket, id, true, stateJson());
        } else {
            reply(socket, id, false, QJsonObject(), error.isEmpty() ? tr("There is nothing to retry.") : error);
        }
    } else if (command == QLatin1String("take_retry_all")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), tr("Sign in to retry failed dictations."));
            return;
        }
        if (m_starting || (m_session && m_session->isActive()) || m_retryApiActive
            || !m_retryCurrentId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("Another recording or retry is already running."));
            return;
        }
        QStringList queue;
        for (const QVariant &value : historyItems(500).toVariantList()) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("canRetry")).toBool()
                && !row.value(QStringLiteral("id")).toString().isEmpty())
                queue.append(row.value(QStringLiteral("id")).toString());
        }
        if (m_retainedAudio) {
            for (const QVariant &value : m_retainedAudio->list(m_auth->userId())) {
                const QString takeId = value.toMap().value(QStringLiteral("takeId")).toString();
                if (!takeId.isEmpty() && !queue.contains(takeId))
                    queue.append(takeId);
            }
        }
        if (queue.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("There are no failed dictations to retry."));
            return;
        }
        m_retryQueue = queue;
        m_retryAll = true;
        startNextRetry();
        reply(socket, id, true, stateJson());
        broadcastState();
    } else if (command == QLatin1String("settings_set")) {
        if (!request.value(QStringLiteral("settings")).isObject()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing settings."));
            return;
        }
        QJsonObject incoming = request.value(QStringLiteral("settings")).toObject();
        if (incoming.contains(QStringLiteral("voiceSendTrigger"))) {
            const QString trigger = incoming.value(QStringLiteral("voiceSendTrigger")).toString();
            if (Kivi::isValidVoiceSendTrigger(trigger))
                incoming.insert(QStringLiteral("voiceSendTrigger"), Kivi::normalizeVoiceSendTrigger(trigger));
            else
                incoming.remove(QStringLiteral("voiceSendTrigger"));
        }
        const bool retentionWas = m_settings.retainFailedTakeAudio;
        QJsonObject merged = m_settings.toJson();
        for (auto it = incoming.begin(); it != incoming.end(); ++it)
            merged.insert(it.key(), it.value());
        m_settings = Settings::fromJson(merged);
        m_settings.save();
        if (retentionWas && !m_settings.retainFailedTakeAudio) {
            ++m_retryGeneration;
            m_retryQueue.clear();
            m_retryApiActive = false;
            if (m_retainedAudio)
                m_retainedAudio->clearAll();
            m_lastTakeRetryable = false;
            broadcastHistory();
        }
        m_cues->setEnabled(m_settings.sounds);
        syncClipboard();
        syncPlayback();
        reply(socket, id, true, stateJson());
        broadcastState();
    } else if (command == QLatin1String("clear_error")) {
        m_error.clear();
        reply(socket, id, true, stateJson());
        broadcastState();
    } else if (command == QLatin1String("otp_request")) {
        if (m_oauthPending) {
            m_auth->cancelGoogleSignIn();
            m_oauthPending = false;
        }
        const QString email = request.value(QStringLiteral("email")).toString().trimmed();
        m_pendingEmail = email;
        m_error.clear();
        m_otpSent = false;
        m_busy = true;
        reply(socket, id, true, stateJson());
        broadcastState();
        m_auth->requestEmailOtp(email, [this](bool ok, const QString &error) {
            m_busy = false;
            if (ok) {
                m_otpSent = true;
                m_error.clear();
            } else {
                m_error = error;
            }
            broadcastState();
        });
    } else if (command == QLatin1String("otp_verify")) {
        if (m_oauthPending) {
            m_auth->cancelGoogleSignIn();
            m_oauthPending = false;
        }
        const QString code = request.value(QStringLiteral("code")).toString();
        m_busy = true;
        m_error.clear();
        reply(socket, id, true, stateJson());
        broadcastState();
        m_auth->submitEmailOtp(code, [this](bool ok, const QString &error) {
            m_busy = false;
            if (ok) {
                m_otpSent = false;
                m_pendingEmail.clear();
                m_error.clear();
                clearShortcuts();
            } else {
                m_error = error;
            }
            broadcastState();
            if (ok) {
                retryOwedPurges();
                reconcileRetainedAudio();
                broadcastHistory();
                loadUsage(nullptr, QJsonValue(), true);
                loadPrivacy(nullptr);
            }
        });
    } else if (command == QLatin1String("login_password")) {
        if (m_oauthPending) {
            m_auth->cancelGoogleSignIn();
            m_oauthPending = false;
        }
        const QString email = request.value(QStringLiteral("email")).toString().trimmed();
        const QString password = request.value(QStringLiteral("password")).toString();
        m_pendingEmail = email;
        m_busy = true;
        m_error.clear();
        reply(socket, id, true, stateJson());
        broadcastState();
        m_auth->signInWithPassword(email, password, [this](bool ok, const QString &error) {
            m_busy = false;
            if (ok) {
                m_pendingEmail.clear();
                m_otpSent = false;
                m_error.clear();
                clearShortcuts();
            } else {
                m_error = error;
            }
            broadcastState();
            if (ok) {
                retryOwedPurges();
                reconcileRetainedAudio();
                broadcastHistory();
                loadUsage(nullptr, QJsonValue(), true);
                loadPrivacy(nullptr);
            }
        });
    } else if (command == QLatin1String("google_signin")) {
        m_pendingEmail.clear();
        m_otpSent = false;
        m_error.clear();
        m_busy = true;
        m_oauthPending = true;
        reply(socket, id, true, stateJson());
        broadcastState();
        m_auth->signInWithGoogle([this](bool ok, const QString &error) {
            m_busy = false;
            m_oauthPending = false;
            if (ok) {
                m_pendingEmail.clear();
                m_otpSent = false;
                m_error.clear();
                clearShortcuts();
            } else {
                m_error = error;
            }
            broadcastState();
            if (ok) {
                retryOwedPurges();
                reconcileRetainedAudio();
                broadcastHistory();
                loadUsage(nullptr, QJsonValue(), true);
                loadPrivacy(nullptr);
            }
        });
    } else if (command == QLatin1String("google_cancel")) {
        m_auth->cancelGoogleSignIn();
        m_busy = false;
        m_oauthPending = false;
        m_error.clear();
        reply(socket, id, true, stateJson());
        broadcastState();
    } else if (command == QLatin1String("sign_out")) {
        m_auth->cancelGoogleSignIn();
        m_oauthPending = false;
        m_starting = false;
        ++m_retryGeneration;
        m_retryQueue.clear();
        m_retryAll = false;
        m_retryApiActive = false;
        m_retryCurrentId.clear();
        m_retryMeta = QJsonObject();
        m_retryPcm.clear();
        if (m_session && m_session->isActive())
            m_session->cancel(QStringLiteral("sign_out"));
        m_phase = QStringLiteral("idle");
        syncPlayback();
        m_partial.clear();
        m_otpSent = false;
        m_busy = false;
        m_pendingEmail.clear();
        m_error.clear();
        m_outputWarning.clear();
        m_lastTakeStatus.clear();
        m_lastTakeRetryable = false;
        m_lastText.clear();
        m_lastRaw.clear();
        m_currentTakeId.clear();
        ++m_editGeneration;
        m_editMode = false;
        m_editPending = false;
        m_editBaseText.clear();
        const QString departingOwner = m_auth->userId();
        m_auth->signOut();
        bool purgeOk = true;
        if (m_retainedAudio && !departingOwner.isEmpty())
            purgeOk = m_retainedAudio->clearOwner(departingOwner);
        if (m_clipboard)
            m_clipboard->clear();
        const bool secretsOk = m_auth->secretsCleared();
        reply(socket, id, true, stateJson());
        broadcastState();
        clearShortcuts();
        retryOwedPurges();
        if (!purgeOk || !secretsOk) {
            m_privacyLocalWarning = !secretsOk
                                        ? tr("Kivi couldn't verify that your sign-in was fully removed from this PC. Sign in and out again, or check your keyring.")
                                        : tr("Your failed recordings couldn't all be removed from this PC. Kivi will retry at the next start.");
            broadcastPrivacy();
        }
    } else if (command == QLatin1String("clipboard_get")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage clipboard history."));
            return;
        }
        reply(socket, id, true, clipboardPayload());
    } else if (command == QLatin1String("clipboard_record")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage clipboard history."));
            return;
        }
        QString source = request.value(QStringLiteral("source")).toString();
        if (source.isEmpty())
            source = QStringLiteral("general");
        if (source != QLatin1String("kivi") && source != QLatin1String("general")) {
            reply(socket, id, false, QJsonObject(), tr("Unknown clipboard source."));
            return;
        }
        const QString text = request.value(QStringLiteral("text")).toString();
        if (text.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("Missing clipboard text."));
            return;
        }
        const bool quiet = source == QLatin1String("general")
                           && QDateTime::currentMSecsSinceEpoch() < m_clipboardQuietUntil;
        if (!m_settings.clipboardHistory || m_settings.incognito || quiet
            || (source == QLatin1String("general") && clipboardSuppressed(text))) {
            reply(socket, id, true, clipboardPayload());
            return;
        }
        if (m_clipboard)
            m_clipboard->recordText(text, source);
        reply(socket, id, true, clipboardPayload());
    } else if (command == QLatin1String("clipboard_remove")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage clipboard history."));
            return;
        }
        const QString text = request.value(QStringLiteral("text")).toString();
        if (text.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("Missing clipboard text."));
            return;
        }
        if (m_clipboard)
            m_clipboard->removeText(text);
        reply(socket, id, true, clipboardPayload());
    } else if (command == QLatin1String("clipboard_clear")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage clipboard history."));
            return;
        }
        if (m_clipboard)
            m_clipboard->clear();
        reply(socket, id, true, clipboardPayload());
    } else if (command == QLatin1String("clipboard_copy")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage clipboard history."));
            return;
        }
        const QString text = request.value(QStringLiteral("text")).toString();
        if (text.isEmpty()) {
            reply(socket, id, false, QJsonObject(), tr("Missing clipboard text."));
            return;
        }
        const QString source = request.value(QStringLiteral("source")).toString();
        if (!source.isEmpty() && source != QLatin1String("kivi") && source != QLatin1String("general")) {
            reply(socket, id, false, QJsonObject(), tr("Unknown clipboard source."));
            return;
        }
        suppressClipboardText(text);
        if (!setClipboard(text)) {
            reply(socket, id, false, QJsonObject(), tr("Could not copy to the clipboard."));
            return;
        }
        if (!source.isEmpty() && !m_settings.incognito && m_settings.clipboardHistory && m_clipboard)
            m_clipboard->recordText(text, source);
        reply(socket, id, true, clipboardPayload());
    } else if (command == QLatin1String("shortcuts_list")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage spoken shortcuts."));
            return;
        }
        loadShortcuts(socket, id);
    } else if (command == QLatin1String("shortcuts_create")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage spoken shortcuts."));
            return;
        }
        const QString trigger = request.value(QStringLiteral("trigger")).toString().trimmed();
        const QString replacement = request.value(QStringLiteral("replacement")).toString();
        const QString description = request.value(QStringLiteral("description")).toString().trimmed();
        const QString invalid = validateShortcut(trigger, replacement, description);
        if (!invalid.isEmpty()) {
            reply(socket, id, false, QJsonObject(), invalid);
            return;
        }
        QPointer<QLocalSocket> client(socket);
        const QJsonValue requestId = id;
        m_shortcutsLoading = true;
        m_shortcutsError.clear();
        broadcastShortcuts();
        const QJsonObject body{
            {QStringLiteral("creation_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {QStringLiteral("trigger"), trigger},
            {QStringLiteral("replacement"), replacement},
            {QStringLiteral("description"), description},
        };
        const quint64 generation = m_shortcutsGeneration;
        m_api->post(QStringLiteral("v1/spoken-shortcuts"), body,
                    [this, client, requestId, generation](bool ok, int, const QJsonObject &json, const QString &error) {
                        if (generation != m_shortcutsGeneration)
                            return;
                        if (!ok) {
                            m_shortcutsLoading = false;
                            m_shortcutsError = error;
                            broadcastShortcuts();
                            if (client)
                                reply(client.data(), requestId, false, QJsonObject(), error);
                            return;
                        }
                        if (client)
                            reply(client.data(), requestId, true, json);
                        loadShortcuts();
                    });
    } else if (command == QLatin1String("shortcuts_update")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage spoken shortcuts."));
            return;
        }
        const QString shortcutId = request.value(QStringLiteral("id")).toString();
        if (shortcutId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing shortcut id."));
            return;
        }
        const QString trigger = request.value(QStringLiteral("trigger")).toString().trimmed();
        const QString replacement = request.value(QStringLiteral("replacement")).toString();
        const QString description = request.value(QStringLiteral("description")).toString().trimmed();
        const QString invalid = validateShortcut(trigger, replacement, description);
        if (!invalid.isEmpty()) {
            reply(socket, id, false, QJsonObject(), invalid);
            return;
        }
        QPointer<QLocalSocket> client(socket);
        const QJsonValue requestId = id;
        m_shortcutsLoading = true;
        m_shortcutsError.clear();
        broadcastShortcuts();
        const QJsonObject body{
            {QStringLiteral("trigger"), trigger},
            {QStringLiteral("replacement"), replacement},
            {QStringLiteral("description"), description},
        };
        const QString path = QStringLiteral("v1/spoken-shortcuts/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(shortcutId));
        const quint64 generation = m_shortcutsGeneration;
        m_api->patch(path, body,
                     [this, client, requestId, generation](bool ok, int, const QJsonObject &json, const QString &error) {
                         if (generation != m_shortcutsGeneration)
                             return;
                         if (!ok) {
                             m_shortcutsLoading = false;
                             m_shortcutsError = error;
                             broadcastShortcuts();
                             if (client)
                                 reply(client.data(), requestId, false, QJsonObject(), error);
                             return;
                         }
                         if (client)
                             reply(client.data(), requestId, true, json);
                         loadShortcuts();
                     });
    } else if (command == QLatin1String("shortcuts_delete")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage spoken shortcuts."));
            return;
        }
        const QString shortcutId = request.value(QStringLiteral("id")).toString();
        if (shortcutId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing shortcut id."));
            return;
        }
        QPointer<QLocalSocket> client(socket);
        const QJsonValue requestId = id;
        m_shortcutsLoading = true;
        m_shortcutsError.clear();
        broadcastShortcuts();
        const QString path = QStringLiteral("v1/spoken-shortcuts/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(shortcutId));
        const quint64 generation = m_shortcutsGeneration;
        m_api->del(path, [this, client, requestId, generation](bool ok, int, const QJsonObject &json,
                                                              const QString &error) {
            if (generation != m_shortcutsGeneration)
                return;
            if (!ok) {
                m_shortcutsLoading = false;
                m_shortcutsError = error;
                broadcastShortcuts();
                if (client)
                    reply(client.data(), requestId, false, QJsonObject(), error);
                return;
            }
            if (client)
                reply(client.data(), requestId, true, json);
            loadShortcuts();
        });
    } else if (command == QLatin1String("memory_get")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        loadMemory(socket, id);
    } else if (command == QLatin1String("memory_create")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString word = request.value(QStringLiteral("canonicalWords")).toString().trimmed();
        if (word.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Add a word or name first."));
            return;
        }
        const QString scopeId = Kivi::everywhereScopeId(m_memoryForest);
        if (scopeId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Memory is still loading. Try again."));
            return;
        }
        const QJsonObject body = Kivi::buildCreateMemoryRequest(
            QUuid::createUuid().toString(QUuid::WithoutBraces), word,
            request.value(QStringLiteral("description")).toString().trimmed(),
            request.value(QStringLiteral("category")).toString(), scopeId,
            request.value(QStringLiteral("heardForm")).toString().trimmed());
        runMemoryMutation("POST", QStringLiteral("v1/memory-forest?dictionary_metadata=1"), body, socket, id);
    } else if (command == QLatin1String("memory_update")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString objectId = request.value(QStringLiteral("id")).toString();
        const QString word = request.value(QStringLiteral("canonicalWords")).toString().trimmed();
        if (objectId.isEmpty() || word.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Add a word or name first."));
            return;
        }
        const QString category = request.value(QStringLiteral("category")).toString();
        const QJsonObject body = Kivi::buildEditMemoryRequest(
            word, request.value(QStringLiteral("description")).toString().trimmed(), category,
            Kivi::resolvedMemoryEditCategories(m_memoryForest, objectId, category));
        const QString path = QStringLiteral("v1/memory-forest/objects/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(objectId))
                             + QStringLiteral("?dictionary_metadata=1");
        runMemoryMutation("PATCH", path, body, socket, id);
    } else if (command == QLatin1String("memory_delete")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString objectId = request.value(QStringLiteral("id")).toString();
        if (objectId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing memory id."));
            return;
        }
        const QString path = QStringLiteral("v1/memory-forest/objects/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(objectId))
                             + QStringLiteral("?dictionary_metadata=1&mode=object");
        runMemoryMutation("DELETE", path, QJsonObject(), socket, id);
    } else if (command == QLatin1String("memory_add_alias")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString ownerId = request.value(QStringLiteral("ownerId")).toString();
        const QString heardForm = request.value(QStringLiteral("heardForm")).toString().trimmed();
        if (ownerId.isEmpty() || heardForm.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Add a wrong form first."));
            return;
        }
        const QJsonObject body = Kivi::buildCreateAliasRequest(
            QUuid::createUuid().toString(QUuid::WithoutBraces), heardForm);
        const QString path = QStringLiteral("v1/memory-forest/objects/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(ownerId))
                             + QStringLiteral("/aliases?dictionary_metadata=1");
        runMemoryMutation("POST", path, body, socket, id);
    } else if (command == QLatin1String("memory_delete_alias")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString aliasId = request.value(QStringLiteral("id")).toString();
        if (aliasId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing alias id."));
            return;
        }
        const QString path = QStringLiteral("v1/memory-forest/objects/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(aliasId))
                             + QStringLiteral("?dictionary_metadata=1&mode=object");
        runMemoryMutation("DELETE", path, QJsonObject(), socket, id);
    } else if (command == QLatin1String("memory_set_learning")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString objectId = request.value(QStringLiteral("id")).toString();
        if (objectId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing memory id."));
            return;
        }
        const QJsonObject body{{QStringLiteral("learning_enabled"),
                                request.value(QStringLiteral("learningEnabled")).toBool(true)}};
        const QString path = QStringLiteral("v1/memory-forest/objects/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(objectId))
                             + QStringLiteral("/learning-enabled?dictionary_metadata=1");
        runMemoryMutation("PUT", path, body, socket, id);
    } else if (command == QLatin1String("memory_restore")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage memory."));
            return;
        }
        const QString tombstoneId = request.value(QStringLiteral("id")).toString();
        if (tombstoneId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing tombstone id."));
            return;
        }
        const QString path = QStringLiteral("v1/memory-forest/tombstones/")
                             + QString::fromLatin1(QUrl::toPercentEncoding(tombstoneId))
                             + QStringLiteral("/restore?dictionary_metadata=1");
        runMemoryMutation("POST", path, QJsonObject(), socket, id);
    } else if (command == QLatin1String("privacy_get")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage privacy and data."));
            return;
        }
        loadPrivacy(socket, id);
    } else if (command == QLatin1String("privacy_set_retention")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage privacy and data."));
            return;
        }
        if (!m_privacyLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Privacy settings are still loading. Try again."));
            return;
        }
        savePrivacyRetention(request.value(QStringLiteral("enabled")).toBool(true), socket, id);
    } else if (command == QLatin1String("privacy_schedule_deletion")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage privacy and data."));
            return;
        }
        if (!m_privacyLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Privacy settings are still loading. Try again."));
            return;
        }
        changePrivacyDeletion(true, socket, id);
    } else if (command == QLatin1String("privacy_cancel_deletion")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage privacy and data."));
            return;
        }
        if (!m_privacyLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Privacy settings are still loading. Try again."));
            return;
        }
        changePrivacyDeletion(false, socket, id);
    } else if (command == QLatin1String("privacy_set_org_policy")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage privacy and data."));
            return;
        }
        if (!m_privacyLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Privacy settings are still loading. Try again."));
            return;
        }
        if (!m_privacyState.value(QStringLiteral("orgRoleKnown")).toBool(false)) {
            reply(socket, id, false, QJsonObject(),
                  QStringLiteral("Organization permissions couldn't be verified. Try opening this page again."));
            return;
        }
        if (!m_privacyState.value(QStringLiteral("orgCanEdit")).toBool(false)) {
            reply(socket, id, false, QJsonObject(),
                  QStringLiteral("Only an organization owner can change this."));
            return;
        }
        if (!m_privacyState.value(QStringLiteral("orgPolicyKnown")).toBool(false)) {
            reply(socket, id, false, QJsonObject(),
                  QStringLiteral("Organization policy couldn't be verified. Reopen this page before relying on this setting."));
            return;
        }
        const bool changeZdr = request.contains(QStringLiteral("enforceZdr"));
        const bool changePrivacyMode = request.contains(QStringLiteral("privacyMode"));
        if (!changeZdr && !changePrivacyMode) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing organization policy change."));
            return;
        }
        savePrivacyOrgPolicy(changeZdr, request.value(QStringLiteral("enforceZdr")).toBool(false),
                             changePrivacyMode, request.value(QStringLiteral("privacyMode")).toBool(false), socket, id);
    } else if (command == QLatin1String("styles_get")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        loadStyles(socket, id);
    } else if (command == QLatin1String("styles_set_romanize")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        saveStyleRomanize(request.value(QStringLiteral("enabled")).toBool(true), socket, id);
    } else if (command == QLatin1String("styles_set_persona_card")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        const QString slug = request.value(QStringLiteral("slug")).toString();
        if (slug.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing style id."));
            return;
        }
        saveStylePersonaCard(slug, request.value(QStringLiteral("card")).toString(), socket, id);
    } else if (command == QLatin1String("styles_assign_app")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        const QString bundleId = request.value(QStringLiteral("bundleId")).toString();
        const QString personaSlug = request.value(QStringLiteral("personaSlug")).toString();
        if (bundleId.isEmpty() || personaSlug.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing app assignment."));
            return;
        }
        saveStyleAppAssignment(bundleId, personaSlug, request.value(QStringLiteral("expectedPersonaSlug")).toString(),
                               socket, id);
    } else if (command == QLatin1String("styles_set_app_tone")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        const QString bundleId = request.value(QStringLiteral("bundleId")).toString();
        const QString personaSlug = request.value(QStringLiteral("personaSlug")).toString();
        if (bundleId.isEmpty() || personaSlug.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing app assignment."));
            return;
        }
        saveStyleAppTone(bundleId, personaSlug, request.value(QStringLiteral("card")).toString(), socket, id);
    } else if (command == QLatin1String("styles_reset_app")
               || command == QLatin1String("styles_undo_app_reset")
               || command == QLatin1String("styles_apply_app_to_style")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        const QString bundleId = request.value(QStringLiteral("bundleId")).toString();
        if (bundleId.isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing app id."));
            return;
        }
        if (command == QLatin1String("styles_reset_app"))
            saveStyleAppReset(bundleId, socket, id);
        else if (command == QLatin1String("styles_undo_app_reset"))
            saveStyleAppUndoReset(bundleId, socket, id);
        else
            saveStyleAppApplyToStyle(bundleId, socket, id);
    } else if (command == QLatin1String("styles_save_rules")) {
        if (!m_auth->signedIn()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Sign in to manage styles."));
            return;
        }
        if (!m_stylesLoaded) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Styles are still loading. Try again."));
            return;
        }
        const QString scope = Kivi::normalizeStyleRuleScope(
            request.value(QStringLiteral("scope")).toString(QStringLiteral("everywhere")));
        const QString personaSlug = request.value(QStringLiteral("scopePersonaSlug"))
                                        .toString(request.value(QStringLiteral("personaSlug")).toString());
        const QString bundleId = request.value(QStringLiteral("scopeBundleId"))
                                     .toString(request.value(QStringLiteral("bundleId")).toString());
        if (scope == QLatin1String("persona") && personaSlug.trimmed().isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing style id."));
            return;
        }
        if (scope == QLatin1String("app") && bundleId.trimmed().isEmpty()) {
            reply(socket, id, false, QJsonObject(), QStringLiteral("Missing app id."));
            return;
        }
        QJsonArray cleaned;
        for (const QJsonValue &value : request.value(QStringLiteral("rules")).toArray()) {
            const QJsonObject input = value.toObject();
            const QString text = input.value(QStringLiteral("text")).toString().trimmed();
            if (text.isEmpty())
                continue;
            QJsonObject entry{{QStringLiteral("text"), text}};
            const QString id = input.value(QStringLiteral("id")).toString();
            if (!id.isEmpty())
                entry.insert(QStringLiteral("id"), id);
            const QString suggestionId = input.value(QStringLiteral("suggestionId")).toString();
            if (!suggestionId.isEmpty())
                entry.insert(QStringLiteral("suggestion_id"), suggestionId);
            cleaned.append(entry);
        }
        QJsonValue excludedRuleIds;
        if (request.contains(QStringLiteral("excludedRuleIds"))) {
            QJsonArray excluded;
            for (const QJsonValue &value : request.value(QStringLiteral("excludedRuleIds")).toArray()) {
                const QString id = value.toString().trimmed();
                if (!id.isEmpty())
                    excluded.append(id);
            }
            excludedRuleIds = excluded;
        }
        const bool includeRevision = request.contains(QStringLiteral("baseRevision"));
        saveStyleRules(cleaned, request.value(QStringLiteral("baseRevision")).toInt(0), includeRevision, scope,
                       personaSlug, bundleId, excludedRuleIds, socket, id);
    } else if (command == QLatin1String("edit_start")) {
        startEdit();
        if (!m_editMode && !m_editPending && m_phase == QLatin1String("idle") && !m_error.isEmpty())
            reply(socket, id, false, QJsonObject(), m_error);
        else
            reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("edit_toggle")) {
        const bool editing = m_editMode || m_editPending;
        if (editing) {
            const bool connecting = m_starting && m_retryCurrentId.isEmpty();
            if (connecting || (m_session && m_session->isActive()))
                stopDictation();
        } else {
            startEdit();
        }
        if (!editing && !m_editMode && !m_editPending && m_phase == QLatin1String("idle") && !m_error.isEmpty())
            reply(socket, id, false, QJsonObject(), m_error);
        else
            reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("edit_stop")) {
        if (m_editMode)
            stopDictation();
        reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("edit_cancel")) {
        cancelDictation();
        reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("stop")) {
        stopDictation();
        reply(socket, id, true, stateJson());
    } else if (command == QLatin1String("start") || command == QLatin1String("toggle")) {
        const bool connecting = m_starting && !m_editMode && m_retryCurrentId.isEmpty();
        bool accepted = true;
        if (command == QLatin1String("toggle") && (connecting || (m_session && m_session->isActive())))
            stopDictation();
        else
            accepted = startDictation();
        reply(socket, id, accepted, accepted ? stateJson() : QJsonObject(), m_error);
    } else if (command == QLatin1String("cancel")) {
        cancelDictation();
        reply(socket, id, true, stateJson());
    } else {
        reply(socket, id, false, QJsonObject(), QStringLiteral("Unknown command: %1").arg(command));
    }
}

bool KiviDaemon::startDictation() {
    if (m_session && m_session->isActive())
        return true;
    if (m_editMode || m_editPending) {
        m_error = tr("Finish the current edit first.");
        broadcastState();
        return false;
    }
    if (!m_auth->signedIn()) {
        m_error = tr("Sign in with your Sarvam account first.");
        broadcastState();
        return false;
    }
    if (m_retryApiActive || !m_retryCurrentId.isEmpty() || m_retryAll) {
        ++m_retryGeneration;
        m_retryQueue.clear();
        m_retryAll = false;
        m_retryApiActive = false;
        if (m_session && m_session->isActive())
            m_session->cancel(QStringLiteral("new_dictation"));
        m_retryCurrentId.clear();
        m_retryMeta = QJsonObject();
        m_retryPcm.clear();
    }
    m_starting = true;
    m_currentTakeId.clear();
    m_partial.clear();
    m_error.clear();
    m_outputWarning.clear();
    resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
    m_lastTakeStatus.clear();
    m_lastTakeRetryable = false;
    m_phase = QStringLiteral("connecting");
    syncPlayback();
    broadcastState();
    m_cues->play(CuePlayer::Cue::Start);
    m_auth->currentBearer([this](bool ok, const QString &bearer, const QString &error) {
        if (!m_starting)
            return;
        if (!ok) {
            m_starting = false;
            m_error = error;
            m_phase = QStringLiteral("idle");
            syncPlayback();
            broadcastState();
            return;
        }
        m_starting = false;
        beginSession(bearer);
    });
    return true;
}

void KiviDaemon::startEdit() {
    if (m_editMode || m_editPending)
        return;
    if (!m_auth->signedIn()) {
        m_error = tr("Sign in with your Sarvam account first.");
        broadcastState();
        return;
    }
    const ActiveWindow window = activeWindow();
    Kivi::ScreenTarget target;
    target.pid = window.pid;
    target.appClass = window.className;
    target.appName = window.className;
    target.windowTitle = window.title;
    bool sensitive = false;
    QString selected = Kivi::captureSelectedText(target, Kivi::kTimings.desktop.editSelectedText, &sensitive);
    if (sensitive) {
        m_error = tr("Kivi doesn't edit passwords or sensitive fields.");
        broadcastState();
        return;
    }
    if (selected.isEmpty()) {
        QString previous;
        if (readClipboard(&previous) && !previous.isEmpty())
            suppressClipboardText(previous);
        m_clipboardQuietUntil = QDateTime::currentMSecsSinceEpoch() + 2500;
        selected = captureClipboardSelection(window, Kivi::kTimings.desktop.copySelection);
        suppressClipboardText(selected);
    }
    if (selected.trimmed().isEmpty()) {
        m_error = tr("Select the text you want to edit first.");
        broadcastState();
        return;
    }
    if (m_retryApiActive || !m_retryCurrentId.isEmpty() || m_retryAll) {
        ++m_retryGeneration;
        m_retryQueue.clear();
        m_retryAll = false;
        m_retryApiActive = false;
        if (m_session && m_session->isActive())
            m_session->cancel(QStringLiteral("new_edit"));
        m_retryCurrentId.clear();
        m_retryMeta = QJsonObject();
        m_retryPcm.clear();
    }
    m_error.clear();
    m_outputWarning.clear();
    m_lastTakeStatus.clear();
    m_lastTakeRetryable = false;
    resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
    m_editMode = true;
    m_editPending = false;
    ++m_editGeneration;
    m_editBaseText = selected;
    m_editAppName = !window.className.isEmpty() ? window.className : window.title;
    m_editAppClass = window.className;
    m_editPid = window.pid;
    m_currentTakeId.clear();
    m_partial.clear();
    m_starting = true;
    m_phase = QStringLiteral("connecting");
    syncPlayback();
    broadcastState();
    m_cues->play(CuePlayer::Cue::Start);
    m_auth->currentBearer([this](bool ok, const QString &bearer, const QString &error) {
        if (!m_starting)
            return;
        if (!ok) {
            m_starting = false;
            m_editMode = false;
            ++m_editGeneration;
            m_editBaseText.clear();
            m_error = error;
            m_phase = QStringLiteral("idle");
            syncPlayback();
            broadcastState();
            return;
        }
        m_starting = false;
        beginSession(bearer);
    });
}

void KiviDaemon::beginSession(const QString &bearer) {
    if (m_session)
        return;
    const bool isRetry = !m_retryCurrentId.isEmpty();
    ActiveWindow window = activeWindow();
    if (isRetry) {
        m_currentTarget = window;
        m_currentAppName = m_retryMeta.value(QStringLiteral("appName")).toString();
        if (m_currentAppName.isEmpty())
            m_currentAppName = !window.className.isEmpty() ? window.className : window.title;
        m_currentAppClass = m_retryMeta.value(QStringLiteral("appClass")).toString();
        if (m_currentAppClass.isEmpty())
            m_currentAppClass = window.className;
        m_targetIsSelf = window.className.compare(QStringLiteral("kivi"), Qt::CaseInsensitive) == 0;
    } else {
        if (m_editMode) {
            window.className = m_editAppClass;
            window.title = m_editAppName;
            window.pid = m_editPid;
            window.valid = !m_editAppClass.isEmpty() || !m_editAppName.isEmpty();
        }
        m_currentTarget = window;
        m_currentAppName = !window.className.isEmpty() ? window.className : window.title;
        m_currentAppClass = window.className;
        // A take started from Kivi's own button stays in Kivi's window; there is no
        // other app to paste into.
        m_targetIsSelf = window.className.compare(QStringLiteral("kivi"), Qt::CaseInsensitive) == 0;
    }

    resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
    m_voiceSendSettings = Kivi::VoiceSendSettings{
        m_settings.voiceSendEnabled,
        m_settings.autoPaste,
        m_settings.voiceSendAutoStop,
        m_settings.voiceSendPressEnter,
        m_settings.voiceSendAllowTerminals,
        m_settings.voiceSendAllowUnverifiedFocus,
    };
    if (Kivi::isValidVoiceSendTrigger(m_settings.voiceSendTrigger))
        m_voiceSendTrigger = Kivi::normalizeVoiceSendTrigger(m_settings.voiceSendTrigger);
    Kivi::VoiceSendTarget voiceTarget;
    voiceTarget.valid = window.valid;
    voiceTarget.hasAddress = !window.address.isEmpty();
    voiceTarget.hasPid = window.pid > 0;
    voiceTarget.hasTitle = !window.title.isEmpty();
    voiceTarget.hasClass = !window.className.isEmpty();
    voiceTarget.self = m_targetIsSelf;
    voiceTarget.sensitive = window.valid && isSensitivePasteTarget(window);
    voiceTarget.terminal = window.valid && isTerminalClass(window.className);
    const Kivi::VoiceSendContext voiceContext{m_editMode, isRetry, false};
    bool voiceEligible = Kivi::voiceSendEligible(m_voiceSendSettings, voiceTarget, voiceContext);
    if (voiceEligible && !m_voiceSendTrigger.isEmpty() && !voiceTarget.terminal) {
        const Kivi::SensitiveFocus focus =
            Kivi::probeSensitiveFocus(screenTargetForWindow(window), Kivi::kTimings.desktop.sensitiveFocus);
        if (focus == Kivi::SensitiveFocus::Sensitive)
            voiceTarget.sensitive = true;
        else if (focus == Kivi::SensitiveFocus::Unknown)
            voiceTarget.sensitiveUnverified = true;
        voiceEligible = Kivi::voiceSendEligible(m_voiceSendSettings, voiceTarget, voiceContext);
    }
    m_voiceSendEligible = voiceEligible && !m_voiceSendTrigger.isEmpty();

    DictationConfig config;
    config.bearer = bearer;
    config.timezone = QString::fromLatin1(QTimeZone::systemTimeZoneId());
    if (isRetry) {
        config.languageHint = m_retryMeta.value(QStringLiteral("languageHint")).toString();
        if (config.languageHint.isEmpty())
            config.languageHint = m_settings.languageHint;
        config.stylePreset = m_retryMeta.value(QStringLiteral("stylePreset")).toString();
        if (config.stylePreset.isEmpty())
            config.stylePreset = m_settings.stylePreset;
        config.appName = m_currentAppName;
        config.appClass = m_currentAppClass;
        config.windowTitle = window.title;
        config.inputDevice = m_settings.inputDevice;
        config.appPid = window.pid;
        config.screenContext = false;
        config.incognito = false;
        config.formattingEnabled = true;
        config.idleTimeoutSecs = m_settings.idleTimeoutSecs;
        config.replayPcm = m_retryPcm;
        config.replayTakeId = m_retryCurrentId;
    } else {
        config.languageHint = m_settings.languageHint;
        config.stylePreset = m_settings.stylePreset;
        config.appName = m_currentAppName;
        config.appClass = m_currentAppClass;
        config.windowTitle = window.title;
        config.inputDevice = m_settings.inputDevice;
        config.appPid = window.pid;
        config.screenContext = !m_editMode && m_settings.screenContext && !m_targetIsSelf;
        config.incognito = m_settings.incognito;
        config.formattingEnabled = !m_editMode;
        if (m_editMode)
            config.stylePreset.clear();
        config.idleTimeoutSecs = m_settings.idleTimeoutSecs;
    }
    config.refreshBearer = [this](std::function<void(bool, const QString &, const QString &)> callback) {
        m_auth->forceRefreshBearer(callback);
    };

    DictationSession *session =
        m_sessionFactory ? m_sessionFactory(config, this) : new DictationSession(config, nullptr, this);
    if (!session) {
        resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
        return;
    }
    m_session = session;
    connect(session, &DictationSession::phaseChanged, this, [this, session](const QString &phase) {
        if (m_session != session)
            return;
        const QString previous = m_phase;
        m_phase = phase;
        syncPlayback();
        broadcastState();
        if (phase == QLatin1String("finishing") && previous != QLatin1String("finishing"))
            m_cues->play(CuePlayer::Cue::Stop);
    });
    connect(session, &DictationSession::audioLevelChanged, this, [this, session](double level) {
        if (m_session != session)
            return;
        broadcastEvent(QJsonObject{{QStringLiteral("event"), QStringLiteral("level")},
                                   {QStringLiteral("level"), qBound(0.0, level, 1.0)}});
    });
    connect(session, &DictationSession::partialReceived, this, [this, session](const QString &text) {
        if (m_session != session)
            return;
        m_partial = text;
        if (m_phase == QLatin1String("listening") && m_settings.voiceSendEnabled && m_settings.autoPaste
            && m_voiceSendEligible && !m_voiceSendPending
            && Kivi::shouldStopForVoiceSend(text, m_voiceSendTrigger, true, m_voiceSendSettings.autoStop)) {
            m_voiceSendPending = true;
            stopDictation();
            return;
        }
        broadcastState();
    });
    connect(session, &DictationSession::finalReceived, this,
            [this, session](const QString &formatted, const QString &raw, const QString &persona,
                            const QString &preset, bool outputSuspect, bool formattingDegraded) {
                if (m_session != session)
                    return;
                handleFinal(formatted, raw, persona, preset, outputSuspect, formattingDegraded);
            });
    connect(session, &DictationSession::failed, this, [this, session](const QString &code, const QString &message) {
        if (m_session != session)
            return;
        handleFailure(code, message);
    });
    connect(session, &DictationSession::finished, this, [this, session] { finishSession(session); });
    session->start();
    m_currentTakeId = session->takeId();
    if (isRetry)
        m_currentTakeId = m_retryCurrentId;
}

void KiviDaemon::stopDictation() {
    if (m_starting) {
        m_starting = false;
        if (m_editMode) {
            m_editMode = false;
            ++m_editGeneration;
            m_editBaseText.clear();
        }
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
        return;
    }
    if (m_session && m_session->isActive()) {
        m_session->stop();
        m_phase = QStringLiteral("finishing");
        syncPlayback();
        broadcastState();
    }
}

void KiviDaemon::cancelDictation() {
    m_starting = false;
    ++m_editGeneration;
    m_editMode = false;
    m_editPending = false;
    m_editBaseText.clear();
    resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
    if (m_session && m_session->isActive())
        m_session->cancel(QStringLiteral("user"));
    m_partial.clear();
    m_error.clear();
    m_phase = QStringLiteral("idle");
    syncPlayback();
    broadcastState();
}

void KiviDaemon::abandonRetry() {
    ++m_retryGeneration;
    if (m_session && m_session->isActive())
        m_session->cancel(QStringLiteral("deleted"));
    m_starting = false;
    m_retryApiActive = false;
    m_retryCurrentId.clear();
    m_retryMeta = QJsonObject();
    m_retryPcm.clear();
    m_partial.clear();
    m_phase = QStringLiteral("idle");
    syncPlayback();
    broadcastState();
    QTimer::singleShot(0, this, [this] { startNextRetry(); });
}

void KiviDaemon::completeRetryHistory(const TakeRecord &record) {
    if (!m_settings.incognito && m_history && !record.id.isEmpty())
        m_history->add(record);
    if (m_retainedAudio)
        m_retainedAudio->remove(record.id);
    m_lastTakeStatus = QStringLiteral("complete");
    m_outputWarning.clear();
    m_lastTakeRetryable = false;
}

void KiviDaemon::handleFinal(const QString &formatted, const QString &raw, const QString &persona,
                             const QString &preset, bool outputSuspect, bool formattingDegraded) {
    Q_UNUSED(persona)
    const bool isRetry = !m_retryCurrentId.isEmpty();
    const bool wasEdit = m_editMode;
    const bool unsafe = outputSuspect || formattingDegraded;
    const QString text = formatted.isEmpty() ? raw : formatted;
    const bool pendingVoiceSend = m_voiceSendPending;
    m_voiceSendPending = false;

    auto metaString = [this](const QString &key, const QString &fallback = QString()) {
        const QString value = m_retryMeta.value(key).toString();
        return value.isEmpty() ? fallback : value;
    };
    const QString stylePreset =
        preset.isEmpty() ? metaString(QStringLiteral("stylePreset"), m_settings.stylePreset) : preset;
    auto recordForTake = [&](const QString &status) {
        TakeRecord record;
        record.id = m_currentTakeId;
        if (isRetry) {
            record.createdAt = QDateTime::fromString(m_retryMeta.value(QStringLiteral("createdAt")).toString(),
                                                     Qt::ISODateWithMs);
            if (!record.createdAt.isValid())
                record.createdAt = QDateTime::currentDateTimeUtc();
            record.mode = metaString(QStringLiteral("mode"), QStringLiteral("dictate"));
            record.appName = metaString(QStringLiteral("appName"), m_currentAppName);
            record.appClass = metaString(QStringLiteral("appClass"), m_currentAppClass);
            record.languageHint = metaString(QStringLiteral("languageHint"), m_settings.languageHint);
            record.durationMs = static_cast<qint64>(m_retryMeta.value(QStringLiteral("durationMs")).toDouble(0));
        } else {
            record.createdAt = QDateTime::currentDateTimeUtc();
            record.mode = QStringLiteral("dictate");
            record.appName = m_currentAppName;
            record.appClass = m_currentAppClass;
            record.languageHint = m_settings.languageHint;
            record.durationMs = m_session ? m_session->elapsedMs() : 0;
        }
        record.stylePreset = stylePreset;
        record.status = status;
        return record;
    };

    if (wasEdit && unsafe) {
        m_editMode = false;
        m_editPending = false;
        ++m_editGeneration;
        m_editBaseText.clear();
        m_partial.clear();
        m_outputWarning = tr("Kivi couldn't safely finish your edit. Nothing was pasted. Try again.");
        m_error = m_outputWarning;
        m_lastTakeStatus = QStringLiteral("rawOnly");
        m_lastTakeRetryable = false;
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
        return;
    }
    if (wasEdit) {
        handleEditInstruction(text);
        return;
    }

    if (unsafe) {
        QString rawText = raw;
        if (rawText.trimmed().isEmpty())
            rawText = formatted;
        QString warning;
        if (formattingDegraded)
            warning = tr("Kivi couldn't finish polishing this take. Raw text kept in Kivi.");
        else
            warning = tr("Kivi couldn't safely finish this take. Raw text kept in Kivi.");
        if (rawText.trimmed().isEmpty())
            warning = tr("Kivi couldn't safely finish your transcript.");
        bool retained = isRetry && m_retainedAudio && m_retainedAudio->contains(m_currentTakeId);
        if (!isRetry && !m_settings.incognito && m_settings.retainFailedTakeAudio && m_retainedAudio
            && !m_currentTakeId.isEmpty()) {
            const QByteArray pcm = m_session ? m_session->recordedPcm() : QByteArray();
            if (!pcm.isEmpty()) {
                QJsonObject meta{
                    {QStringLiteral("mode"), QStringLiteral("dictate")},
                    {QStringLiteral("status"), QStringLiteral("rawOnly")},
                    {QStringLiteral("label"), QStringLiteral("unsafe_final")},
                    {QStringLiteral("resolved"), false},
                    {QStringLiteral("rawText"), rawText},
                    {QStringLiteral("error"), warning},
                    {QStringLiteral("appName"), m_currentAppName},
                    {QStringLiteral("appClass"), m_currentAppClass},
                    {QStringLiteral("languageHint"), m_settings.languageHint},
                    {QStringLiteral("stylePreset"), stylePreset},
                    {QStringLiteral("orgId"), m_auth ? m_auth->orgId() : QString()},
                    {QStringLiteral("workspaceId"), m_auth ? m_auth->workspaceId() : QString()},
                    {QStringLiteral("createdAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                };
                retained = m_retainedAudio->save(m_currentTakeId,
                                                 m_auth && m_auth->signedIn() ? m_auth->userId() : QString(),
                                                 pcm, Kivi::kSampleRate, 1, meta);
            }
        }
        if (!m_settings.incognito && !m_currentTakeId.isEmpty() && !rawText.trimmed().isEmpty()) {
            TakeRecord record = recordForTake(QStringLiteral("rawOnly"));
            record.rawText = rawText;
            record.formattedText.clear();
            record.error = warning;
            m_history->add(record);
        }
        if (retained)
            warning += QStringLiteral(" ") + tr("Click Retry to finish.");
        m_lastText = rawText;
        m_lastRaw = rawText;
        m_lastTextAt = recordForTake(QStringLiteral("rawOnly")).createdAt;
        m_outputWarning = warning;
        m_lastTakeStatus = QStringLiteral("rawOnly");
        m_lastTakeRetryable = retained;
        m_partial.clear();
        m_error.clear();
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
        broadcastHistory();
        if (m_auth && m_auth->signedIn())
            loadUsage(nullptr, QJsonValue(), true);
        m_cues->play(CuePlayer::Cue::Complete);
        return;
    }

    const bool liveVoiceAllowed =
        m_voiceSendEligible && m_settings.voiceSendEnabled && m_settings.autoPaste;
    const Kivi::VoiceSendDecision voice =
        Kivi::resolveVoiceSendFinal(formatted, m_voiceSendTrigger, liveVoiceAllowed,
                                    m_voiceSendSettings.pressEnter, m_voiceSendSettings.allowTerminals,
                                    isTerminalClass(m_currentTarget.className), pendingVoiceSend);
    const QString finalText = voice.matched ? voice.text : text;
    const bool voiceSubmit = voice.matched && voice.submit;
    QString voiceWarning;
    if (voice.warning) {
        if (voice.terminalWithheld) {
            if (finalText.trimmed().isEmpty())
                voiceWarning =
                    tr("The trigger left no text to paste, and Kivi didn't press Enter in a terminal.");
            else
                voiceWarning = tr("Kivi pasted the text without pressing Enter in a terminal. Turn on Enter in terminals in Settings to allow it.");
        } else if (voice.emptyNoEnter)
            voiceWarning = tr("Voice send is set not to press Enter, and the trigger left no text to paste.");
        else if (formatted.trimmed().isEmpty())
            voiceWarning = tr("Kivi stopped on the send word, but the final text was empty. Nothing was sent.");
        else
            voiceWarning =
                tr("Kivi stopped on the send word, but the final transcript did not end with it. Nothing was sent.");
    }

    TakeRecord record = recordForTake(QStringLiteral("complete"));
    record.rawText = raw;
    record.formattedText = finalText;
    record.error.clear();
    const bool skipEmptyVoiceHistory = voice.matched && finalText.trimmed().isEmpty();
    if (isRetry) {
        completeRetryHistory(record);
    } else if (!skipEmptyVoiceHistory && !m_settings.incognito && !record.id.isEmpty()) {
        m_history->add(record);
    }
    if (!isRetry) {
        m_outputWarning.clear();
        if (!voiceWarning.isEmpty())
            m_outputWarning = voiceWarning;
        m_lastTakeStatus = QStringLiteral("complete");
        m_lastTakeRetryable = false;
    }
    m_lastText = finalText;
    m_lastRaw = raw;
    m_lastTextAt = record.createdAt;
    m_partial.clear();
    m_error.clear();
    m_phase = QStringLiteral("idle");
    syncPlayback();
    broadcastState();
    broadcastHistory();
    if (m_auth && m_auth->signedIn())
        loadUsage(nullptr, QJsonValue(), true);
    m_cues->play(CuePlayer::Cue::Complete);

    const bool hasPayload = !finalText.trimmed().isEmpty();
    if (!m_targetIsSelf && (hasPayload || voiceSubmit)) {
        if (hasPayload) {
            suppressClipboardText(finalText);
            if (m_settings.autoPaste) {
                QString previous;
                if (readClipboard(&previous) && !previous.isEmpty())
                    suppressClipboardText(previous);
            }
        }
        PasteOptions options;
        options.submit = voiceSubmit;
        options.allowTerminalSubmit = m_voiceSendSettings.allowTerminals;
        options.allowUnverifiedFocus = m_voiceSendSettings.allowUnverifiedFocus;
        options.requireStrictTarget = voice.matched;
        const PasteResult paste =
            pasteToActiveApp(finalText, m_settings.autoPaste, m_currentTarget, m_targetIsSelf, options);
        if (paste.ok) {
            if (hasPayload)
                recordKiviClipboard(finalText);
            if (voiceSubmit && !paste.submitted) {
                m_error = paste.message.isEmpty() ? tr("Kivi could not press Enter.") : paste.message;
                broadcastState();
            }
        } else {
            m_error = paste.message.isEmpty() ? tr("Could not paste the text.") : paste.message;
            broadcastState();
        }
    }
}

void KiviDaemon::handleEditInstruction(const QString &instruction) {
    const QString request = instruction.trimmed();
    const qint64 duration = m_session ? m_session->elapsedMs() : 0;
    if (request.isEmpty()) {
        m_error = tr("I didn't catch the edit instruction. Try again.");
        m_editMode = false;
        m_editPending = false;
        ++m_editGeneration;
        m_editBaseText.clear();
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
        return;
    }
    const quint64 generation = m_editGeneration;
    const QString baseText = m_editBaseText;
    const QString appClass = m_editAppClass;
    const QString appName = m_editAppName;
    const qint64 targetPid = m_editPid;
    m_editPending = true;
    const QJsonObject body = Kivi::buildTextEditRequest(baseText, request, appClass, appName);
    m_api->post(QStringLiteral("v1/edit"), body,
                [this, generation, request, appClass, appName, targetPid, duration](
                    bool ok, int, const QJsonObject &json, const QString &error) {
                    if (generation != m_editGeneration)
                        return;
                    m_editPending = false;
                    m_editMode = false;
                    m_editBaseText.clear();
                    m_phase = QStringLiteral("idle");
                    syncPlayback();
                    if (!ok) {
                        m_error = error;
                        broadcastState();
                        return;
                    }
                    const QString edited = Kivi::editResultText(json);
                    if (edited.isEmpty()) {
                        m_error = tr("Kivi returned an empty edit.");
                        broadcastState();
                        return;
                    }
                    ActiveWindow expected;
                    expected.className = appClass;
                    expected.pid = targetPid;
                    expected.valid = !appClass.isEmpty() || !appName.isEmpty();
                    m_currentTarget = expected;
                    m_error.clear();
                    m_lastText = edited;
                    m_lastRaw = request;
                    m_partial.clear();
                    TakeRecord record;
                    record.id = m_currentTakeId;
                    record.createdAt = QDateTime::currentDateTimeUtc();
                    record.mode = QStringLiteral("edit");
                    record.status = QStringLiteral("complete");
                    record.rawText = request;
                    record.formattedText = edited;
                    record.appName = appName;
                    record.appClass = appClass;
                    record.languageHint = m_settings.languageHint;
                    record.stylePreset = m_settings.stylePreset;
                    record.durationMs = duration;
                    record.error.clear();
                    m_lastTextAt = record.createdAt;
                    if (!m_settings.incognito && !record.id.isEmpty())
                        m_history->add(record);
                    broadcastState();
                    broadcastHistory();
                    if (m_auth->signedIn())
                        loadUsage(nullptr, QJsonValue(), true);
                    m_cues->play(CuePlayer::Cue::Complete);
                    suppressClipboardText(edited);
                    if (m_settings.autoPaste) {
                        QString previous;
                        if (readClipboard(&previous) && !previous.isEmpty())
                            suppressClipboardText(previous);
                    }
                    const bool editSelf = appClass.compare(QStringLiteral("kivi"), Qt::CaseInsensitive) == 0;
                    const PasteResult paste =
                        pasteToActiveApp(edited, m_settings.autoPaste, expected, editSelf);
                    if (paste.ok) {
                        recordKiviClipboard(edited);
                    } else {
                        m_error = paste.message.isEmpty() ? tr("Could not paste the edited text.")
                                                           : paste.message;
                    }
                    if (!m_error.isEmpty())
                        broadcastState();
                });
}

void KiviDaemon::handleFailure(const QString &code, const QString &message) {
    const bool isRetry = !m_retryCurrentId.isEmpty();
    const bool wasEdit = m_editMode;
    resetVoiceSendState(&m_voiceSendSettings, &m_voiceSendTrigger, &m_voiceSendEligible, &m_voiceSendPending);
    const QByteArray pcm = m_session ? m_session->recordedPcm() : QByteArray();
    m_editMode = false;
    m_editPending = false;
    ++m_editGeneration;
    m_editBaseText.clear();
    TakeRecord record;
    record.id = m_currentTakeId;
    if (isRetry) {
        record.createdAt = QDateTime::fromString(m_retryMeta.value(QStringLiteral("createdAt")).toString(),
                                                 Qt::ISODateWithMs);
        if (!record.createdAt.isValid())
            record.createdAt = QDateTime::currentDateTimeUtc();
        record.mode = m_retryMeta.value(QStringLiteral("mode")).toString(QStringLiteral("dictate"));
        record.appName = m_retryMeta.value(QStringLiteral("appName")).toString(m_currentAppName);
        record.appClass = m_retryMeta.value(QStringLiteral("appClass")).toString(m_currentAppClass);
        record.languageHint = m_retryMeta.value(QStringLiteral("languageHint")).toString(m_settings.languageHint);
        record.stylePreset = m_retryMeta.value(QStringLiteral("stylePreset")).toString(m_settings.stylePreset);
        record.durationMs = static_cast<qint64>(m_retryMeta.value(QStringLiteral("durationMs")).toDouble(0));
        record.rawText = m_retryMeta.value(QStringLiteral("rawText")).toString();
    } else {
        record.createdAt = QDateTime::currentDateTimeUtc();
        record.mode = QStringLiteral("dictate");
        record.appName = m_currentAppName;
        record.appClass = m_currentAppClass;
        record.languageHint = m_settings.languageHint;
        record.stylePreset = m_settings.stylePreset;
        record.durationMs = m_session ? m_session->elapsedMs() : 0;
    }
    record.status = QStringLiteral("failed");
    record.error = message.isEmpty() ? code : message;
    bool retained = false;
    if (isRetry) {
        retained = m_retainedAudio && m_retainedAudio->contains(record.id);
        if (!m_settings.incognito && !wasEdit && !record.id.isEmpty())
            m_history->add(record);
    } else {
        if (!wasEdit && !m_settings.incognito && !record.id.isEmpty())
            m_history->add(record);
        if (!wasEdit && !m_settings.incognito && m_settings.retainFailedTakeAudio && m_retainedAudio
            && !record.id.isEmpty() && !pcm.isEmpty()) {
            QJsonObject meta{
                {QStringLiteral("mode"), QStringLiteral("dictate")},
                {QStringLiteral("status"), QStringLiteral("failed")},
                {QStringLiteral("label"), code},
                {QStringLiteral("resolved"), false},
                {QStringLiteral("error"), record.error},
                {QStringLiteral("appName"), m_currentAppName},
                {QStringLiteral("appClass"), m_currentAppClass},
                {QStringLiteral("languageHint"), m_settings.languageHint},
                {QStringLiteral("stylePreset"), m_settings.stylePreset},
                {QStringLiteral("durationMs"), record.durationMs},
                {QStringLiteral("orgId"), m_auth ? m_auth->orgId() : QString()},
                {QStringLiteral("workspaceId"), m_auth ? m_auth->workspaceId() : QString()},
                {QStringLiteral("createdAt"), record.createdAt.toString(Qt::ISODateWithMs)},
            };
            retained = m_retainedAudio->save(record.id,
                                             m_auth && m_auth->signedIn() ? m_auth->userId() : QString(),
                                             pcm, Kivi::kSampleRate, 1, meta);
        }
    }

    m_error = record.error;
    m_outputWarning.clear();
    m_lastTakeStatus = QStringLiteral("failed");
    m_lastTakeRetryable = retained;
    m_partial.clear();
    m_phase = QStringLiteral("idle");
    syncPlayback();
    broadcastState();
    if (!wasEdit)
        broadcastHistory();
    if (m_auth && m_auth->signedIn())
        loadUsage(nullptr, QJsonValue(), true);

    if (code == QLatin1String("UNAUTHORIZED") && !isRetry)
        m_auth->forceRefreshBearer([](bool, const QString &, const QString &) {});
}

void KiviDaemon::finishSession(DictationSession *session) {
    if (m_session != session)
        return;
    const bool wasRetry = !m_retryCurrentId.isEmpty();
    m_voiceSendPending = false;
    m_session = nullptr;
    session->deleteLater();
    if (wasRetry) {
        m_retryCurrentId.clear();
        m_retryMeta = QJsonObject();
        m_retryPcm.clear();
        m_retryApiActive = false;
        broadcastState();
        QTimer::singleShot(0, this, [this] { startNextRetry(); });
    }
    if (!m_editPending && m_phase != QLatin1String("idle")) {
        m_phase = QStringLiteral("idle");
        syncPlayback();
        broadcastState();
    }
}

bool KiviDaemon::beginRetryForTake(const QString &takeId, QString *error) {
    if (takeId.isEmpty() || !m_auth || !m_auth->signedIn()) {
        if (error)
            *error = tr("Sign in to retry a failed dictation.");
        return false;
    }
    if (m_retainedAudio && m_retainedAudio->contains(takeId)) {
        QByteArray pcm;
        QJsonObject meta;
        if (!m_retainedAudio->load(takeId, &pcm, &meta) || pcm.isEmpty()) {
            if (error)
                *error = tr("This recording could not be loaded for retry.");
            return false;
        }
        m_retryCurrentId = takeId;
        m_retryMeta = meta;
        m_retryPcm = pcm;
        m_starting = true;
        m_error.clear();
        m_outputWarning.clear();
        m_phase = QStringLiteral("connecting");
        syncPlayback();
        broadcastState();
        m_auth->currentBearer([this, takeId](bool ok, const QString &bearer, const QString &err) {
            if (!m_starting || takeId != m_retryCurrentId)
                return;
            m_starting = false;
            if (!ok) {
                m_error = err;
                m_outputWarning.clear();
                m_lastTakeStatus = QStringLiteral("failed");
                m_retryCurrentId.clear();
                m_retryMeta = QJsonObject();
                m_retryPcm.clear();
                m_phase = QStringLiteral("idle");
                syncPlayback();
                broadcastState();
                startNextRetry();
                return;
            }
            beginSession(bearer);
        });
        return true;
    }
    // No recording left: recover retained raw text through format-preview.
    for (const QVariant &value : m_history->list(500)) {
        const QVariantMap row = value.toMap();
        if (row.value(QStringLiteral("id")).toString() != takeId)
            continue;
        const QString rawText = row.value(QStringLiteral("raw_text")).toString();
        if (rawText.trimmed().isEmpty()) {
            if (error)
                *error = tr("There is no recording or text to retry for this take.");
            return false;
        }
        QJsonObject meta{
            {QStringLiteral("createdAt"), row.value(QStringLiteral("created_at")).toString()},
            {QStringLiteral("mode"), row.value(QStringLiteral("mode")).toString().isEmpty()
                                         ? QStringLiteral("dictate")
                                         : row.value(QStringLiteral("mode")).toString()},
            {QStringLiteral("appName"), row.value(QStringLiteral("app_name")).toString()},
            {QStringLiteral("appClass"), row.value(QStringLiteral("app_class")).toString()},
            {QStringLiteral("languageHint"), row.value(QStringLiteral("language_hint")).toString()},
            {QStringLiteral("stylePreset"), row.value(QStringLiteral("style_preset")).toString()},
            {QStringLiteral("durationMs"), row.value(QStringLiteral("duration_ms")).toLongLong()},
        };
        m_retryCurrentId = takeId;
        m_retryMeta = meta;
        m_retryPcm.clear();
        m_retryApiActive = true;
        m_error.clear();
        m_outputWarning.clear();
        m_phase = QStringLiteral("connecting");
        syncPlayback();
        broadcastState();
        retryRawText(takeId, rawText, meta);
        return true;
    }
    if (error)
        *error = tr("This failed dictation is no longer available to retry.");
    return false;
}

void KiviDaemon::retryRawText(const QString &takeId, const QString &rawText, const QJsonObject &meta) {
    const quint64 retryGeneration = m_retryGeneration;
    QString preset = meta.value(QStringLiteral("stylePreset")).toString();
    if (preset.isEmpty())
        preset = m_settings.stylePreset;
    if (preset.isEmpty())
        preset = QStringLiteral("casual");
    QJsonObject body{
        {QStringLiteral("raw_text"), rawText},
        {QStringLiteral("base_preset"), preset},
    };
    m_api->post(QStringLiteral("v1/format-preview"), body,
                [this, takeId, rawText, meta, preset, retryGeneration](bool ok, int, const QJsonObject &json,
                                                              const QString &error) {
                    if (retryGeneration != m_retryGeneration)
                        return;
                    m_retryApiActive = false;
                    bool success = false;
                    QString failure;
                    if (!ok) {
                        failure = error.isEmpty() ? tr("Kivi could not retry this dictation.") : error;
                    } else {
                        const QString formatted = json.value(QStringLiteral("formatted")).toString();
                        const QJsonValue degraded = json.value(QStringLiteral("formatting_degraded"));
                        const QJsonValue suspect = json.value(QStringLiteral("output_suspect"));
                        const bool clean = !formatted.trimmed().isEmpty() && degraded.isBool()
                                           && !degraded.toBool() && suspect.isBool() && !suspect.toBool();
                        if (!clean) {
                            failure = tr("Kivi couldn't safely finish this take. Raw text kept in Kivi.");
                        } else {
                            TakeRecord record;
                            record.id = takeId;
                            record.createdAt = QDateTime::fromString(
                                meta.value(QStringLiteral("createdAt")).toString(), Qt::ISODateWithMs);
                            if (!record.createdAt.isValid())
                                record.createdAt = QDateTime::currentDateTimeUtc();
                            record.mode = meta.value(QStringLiteral("mode")).toString(QStringLiteral("dictate"));
                            record.status = QStringLiteral("complete");
                            record.rawText = rawText;
                            record.formattedText = formatted;
                            record.appName = meta.value(QStringLiteral("appName")).toString();
                            record.appClass = meta.value(QStringLiteral("appClass")).toString();
                            record.languageHint = meta.value(QStringLiteral("languageHint")).toString();
                            record.stylePreset = preset;
                            record.durationMs = static_cast<qint64>(
                                meta.value(QStringLiteral("durationMs")).toDouble(0));
                            completeRetryHistory(record);
                            m_lastText = formatted;
                            m_lastRaw = rawText;
                            m_lastTextAt = record.createdAt;
                            m_error.clear();
                            const ActiveWindow target = activeWindow();
                            const bool self =
                                target.className.compare(QStringLiteral("kivi"), Qt::CaseInsensitive) == 0;
                            suppressClipboardText(formatted);
                            if (m_settings.autoPaste) {
                                QString previous;
                                if (readClipboard(&previous) && !previous.isEmpty())
                                    suppressClipboardText(previous);
                            }
                            const PasteResult paste =
                                pasteToActiveApp(formatted, m_settings.autoPaste, target, self);
                            if (paste.ok)
                                recordKiviClipboard(formatted);
                            else
                                m_error = paste.message.isEmpty() ? tr("Could not paste the text.")
                                                                  : paste.message;
                            success = true;
                        }
                    }
                    if (!success) {
                        m_error = failure;
                        m_outputWarning = failure;
                        m_lastTakeStatus = QStringLiteral("rawOnly");
                        m_lastTakeRetryable = m_retainedAudio && m_retainedAudio->contains(takeId);
                    }
                    m_retryCurrentId.clear();
                    m_retryMeta = QJsonObject();
                    m_retryPcm.clear();
                    m_phase = QStringLiteral("idle");
                    syncPlayback();
                    broadcastState();
                    broadcastHistory();
                    if (m_auth && m_auth->signedIn())
                        loadUsage(nullptr, QJsonValue(), true);
                    startNextRetry();
                });
}

void KiviDaemon::startNextRetry() {
    if ((m_session && m_session->isActive()) || m_starting || m_retryApiActive
        || !m_retryCurrentId.isEmpty())
        return;
    if (m_retryQueue.isEmpty()) {
        m_retryAll = false;
        return;
    }
    while (!m_retryQueue.isEmpty()) {
        const QString takeId = m_retryQueue.takeFirst();
        QString error;
        if (beginRetryForTake(takeId, &error))
            return;
        m_error = error;
    }
    m_retryAll = false;
    m_phase = QStringLiteral("idle");
    syncPlayback();
    broadcastState();
}
