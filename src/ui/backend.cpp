#include "ui/backend.h"
#include "audio/devices.h"
#include "audio/playback.h"

#include "account/memory.h"
#include "core/paths.h"
#include "account/styles.h"
#include "desktop/platform.h"
#include "core/trigger.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>

Backend::~Backend() {
    m_reconnect.stop();
    m_socket.disconnect(this);
    m_socket.abort();
}

Backend::Backend(QObject *parent) : QObject(parent) {
    m_reconnect.setInterval(Kivi::kTimings.ipc.windowReconnect);
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        if (m_wantsConnection && !m_connected && m_socket.state() == QLocalSocket::UnconnectedState) {
            m_socket.connectToServer(KiviPaths::socketPath());
            if (m_socket.state() == QLocalSocket::UnconnectedState)
                startService();
        }
    });
    connect(&m_socket, &QLocalSocket::connected, this, [this] {
        m_connected = true;
        m_startRefused = false;
        m_connectedFor.start();
        m_reconnect.stop();
        emit changed();
    });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        onDisconnected();
        if (m_wantsConnection && !m_reconnect.isActive())
            m_reconnect.start();
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        onDisconnected();
        if (m_wantsConnection && !m_reconnect.isActive())
            m_reconnect.start();
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, &Backend::onReadyRead);
}

void Backend::connectToDaemon() {
    m_wantsConnection = true;
    if (m_socket.state() == QLocalSocket::UnconnectedState)
        m_socket.connectToServer(KiviPaths::socketPath());
    else if (m_socket.state() == QLocalSocket::ConnectedState)
        m_reconnect.stop();
}

void Backend::keepServiceRunning(std::function<bool()> start, int retryMs) {
    m_startService = std::move(start);
    m_retryMs = retryMs;
    m_reconnect.setInterval(qMin(Kivi::kTimings.ipc.windowReconnect, retryMs));
}

void Backend::startService() {
    if (!m_startService || !m_nextStart.hasExpired())
        return;
    m_nextStart.setRemainingTime(qMin(m_retryMs << qMin(m_starts, 4), longestWaitMs()));
    ++m_starts;
    m_startRefused = !m_startService();
    emit changed();
}

void Backend::onDisconnected() {
    if (!m_connected)
        return;
    m_connected = false;
    if (m_connectedFor.hasExpired(longestWaitMs())) {
        m_starts = 0;
        m_nextStart = QDeadlineTimer();
    }
    emit changed();
}

void Backend::onReadyRead() {
    m_buffer.append(m_socket.readAll());
    int newline = -1;
    while ((newline = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(newline).trimmed();
        m_buffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject())
            continue;
        const QJsonObject object = document.object();
        const QString event = object.value(QStringLiteral("event")).toString();
        if (event == QLatin1String("state")) {
            applyState(object.value(QStringLiteral("state")).toObject());
            emit changed();
        } else if (event == QLatin1String("history")) {
            m_history = object.value(QStringLiteral("items")).toArray().toVariantList();
            emit historyChanged();
        } else if (event == QLatin1String("clipboard")) {
            applyClipboard(object);
            emit clipboardChanged();
        } else if (event == QLatin1String("shortcuts")) {
            applyShortcuts(object);
            emit shortcutsChanged();
        } else if (event == QLatin1String("memory")) {
            applyMemory(object);
            emit memoryChanged();
        } else if (event == QLatin1String("privacy")) {
            applyPrivacy(object);
            emit privacyChanged();
        } else if (event == QLatin1String("styles")) {
            applyStyles(object);
            emit stylesChanged();
        } else if (event == QLatin1String("usage")) {
            applyUsage(object);
            emit planUsageChanged();
        } else if (event == QLatin1String("level")) {
            const double level = qBound(0.0, object.value(QStringLiteral("level")).toDouble(), 1.0);
            if (level != m_micLevel) {
                m_micLevel = level;
                emit micLevelChanged();
            }
        } else if (object.contains(QStringLiteral("ok"))) {
            const QJsonValue id = object.value(QStringLiteral("id"));
            const int replyId = id.isString() ? m_itemRequestIds.take(id.toString()) : id.toInt();
            const bool shortcutReply = m_shortcutRequestIds.remove(replyId);
            const bool clipboardReply = m_clipboardRequestIds.remove(replyId);
            const bool memoryReply = m_memoryRequestIds.remove(replyId);
            const bool privacyReply = m_privacyRequestIds.remove(replyId);
            const bool stylesReply = m_stylesRequestIds.remove(replyId);
            const bool usageReply = m_usageRequestIds.remove(replyId);
            if (!object.value(QStringLiteral("ok")).toBool() && object.value(QStringLiteral("error")).isString()) {
                const QString error = object.value(QStringLiteral("error")).toString();
                if (shortcutReply) {
                    m_shortcutsLoading = false;
                    m_shortcutsError = error;
                    emit shortcutsChanged();
                } else if (clipboardReply) {
                    m_clipboardLoading = false;
                    m_clipboardError = error;
                    emit clipboardChanged();
                } else if (memoryReply) {
                    m_memoryLoading = false;
                    m_memoryError = error;
                    emit memoryChanged();
                } else if (privacyReply) {
                    m_privacyLoading = false;
                    m_privacyError = error;
                    emit privacyChanged();
                } else if (stylesReply) {
                    m_stylesLoading = false;
                    m_stylesError = error;
                    emit stylesChanged();
                } else if (usageReply) {
                    m_planUsage.insert(QStringLiteral("loading"), false);
                    m_planUsage.insert(QStringLiteral("error"), error);
                    emit planUsageChanged();
                } else {
                    m_error = error;
                    emit changed();
                }
            }
            const QJsonObject result = object.value(QStringLiteral("result")).toObject();
            if (clipboardReply && result.contains(QStringLiteral("rows"))) {
                applyClipboard(result);
                emit clipboardChanged();
            }
            if (result.value(QStringLiteral("items")).isArray()) {
                m_history = result.value(QStringLiteral("items")).toArray().toVariantList();
                emit historyChanged();
            }
            if (usageReply && result.contains(QStringLiteral("loaded"))) {
                applyUsage(result);
                emit planUsageChanged();
            }
            emit requestFinished(replyId, object.value(QStringLiteral("ok")).toBool());
        }
    }
}

void Backend::applyUsage(const QJsonObject &event) {
    m_planUsage = event.toVariantMap();
    m_planUsage.remove(QStringLiteral("event"));
}

void Backend::applyClipboard(const QJsonObject &event) {
    m_clipboardRows = event.value(QStringLiteral("rows")).toArray().toVariantList();
    m_clipboardCount = event.value(QStringLiteral("count")).toInt();
    m_clipboardEnabled = event.value(QStringLiteral("enabled")).toBool(false);
    m_clipboardOwner = event.value(QStringLiteral("owner")).toString();
    m_clipboardError = event.value(QStringLiteral("error")).toString();
    m_clipboardLoading = event.value(QStringLiteral("loading")).toBool(false);
}

void Backend::applyState(const QJsonObject &state) {
    const bool wasSignedIn = m_signedIn;
    m_signedIn = state.value(QStringLiteral("signedIn")).toBool();
    if (wasSignedIn && !m_signedIn) {
        m_privacyRequestIds.clear();
        m_stylesRequestIds.clear();
        m_usageRequestIds.clear();
        m_planUsage.clear();
        emit planUsageChanged();
        m_privacyLoading = false;
        m_stylesLoading = false;
        m_privacyError.clear();
        m_stylesError.clear();
        m_stylesUndoResetBundleId.clear();
        m_stylesUndoResetAvailable = false;
        m_clipboardRequestIds.clear();
        m_clipboardLoading = false;
        m_clipboardRows = QVariantList();
        m_clipboardCount = 0;
        m_clipboardEnabled = false;
        m_clipboardOwner.clear();
        m_clipboardError.clear();
        emit clipboardChanged();
    }
    m_email = state.value(QStringLiteral("email")).toString();
    m_name = state.value(QStringLiteral("name")).toString();
    m_phase = state.value(QStringLiteral("phase")).toString(QStringLiteral("idle"));
    if (m_phase == QLatin1String("idle") && m_micLevel != 0.0) {
        m_micLevel = 0.0;
        emit micLevelChanged();
    }
    m_partialText = state.value(QStringLiteral("partial")).toString();
    m_lastText = state.value(QStringLiteral("lastText")).toString();
    m_lastRaw = state.value(QStringLiteral("lastRaw")).toString();
    m_error = state.value(QStringLiteral("error")).toString();
    m_outputWarning = state.value(QStringLiteral("outputWarning")).toString();
    m_lastTakeStatus = state.value(QStringLiteral("lastTakeStatus")).toString();
    m_lastTakeRetryable = state.value(QStringLiteral("lastTakeRetryable")).toBool();
    m_lastTakeId = state.value(QStringLiteral("lastTakeId")).toString();
    m_retrying = state.value(QStringLiteral("retrying")).toBool();
    m_otpSent = state.value(QStringLiteral("otpSent")).toBool();
    m_busy = state.value(QStringLiteral("busy")).toBool();
    m_oauthPending = state.value(QStringLiteral("oauthPending")).toBool();
    const QJsonObject settings = state.value(QStringLiteral("settings")).toObject();
    m_languageHint = settings.value(QStringLiteral("languageHint")).toString();
    m_stylePreset = settings.value(QStringLiteral("stylePreset")).toString();
    m_appearance = settings.value(QStringLiteral("appearance")).toString(QStringLiteral("system"));
    m_autoPaste = settings.value(QStringLiteral("autoPaste")).toBool(true);
    m_voiceSendEnabled = settings.value(QStringLiteral("voiceSendEnabled")).toBool(false);
    m_voiceSendTrigger =
        settings.value(QStringLiteral("voiceSendTrigger")).toString(QStringLiteral("send"));
    m_voiceSendAutoStop = settings.value(QStringLiteral("voiceSendAutoStop")).toBool(true);
    m_voiceSendPressEnter = settings.value(QStringLiteral("voiceSendPressEnter")).toBool(true);
    m_voiceSendAllowTerminals =
        settings.value(QStringLiteral("voiceSendAllowTerminals")).toBool(false);
    m_voiceSendAllowUnverifiedFocus =
        settings.value(QStringLiteral("voiceSendAllowUnverifiedFocus")).toBool(false);
    m_screenContext = settings.value(QStringLiteral("screenContext")).toBool(false);
    m_clipboardHistory = settings.value(QStringLiteral("clipboardHistory")).toBool(false);
    m_incognito = settings.value(QStringLiteral("incognito")).toBool(false);
    m_retainFailedTakeAudio = settings.value(QStringLiteral("retainFailedTakeAudio")).toBool(true);
    m_idleTimeoutSecs = qBound(30, settings.value(QStringLiteral("idleTimeoutSecs")).toInt(180), 1800);
    m_pillVisibility = settings.value(QStringLiteral("pillVisibility")).toString(QStringLiteral("show"));
    m_pillPosition = settings.value(QStringLiteral("pillPosition")).toString(QStringLiteral("bottom"));
    m_pillScale = qBound(0.8, settings.value(QStringLiteral("pillScale")).toDouble(1.3), 1.6);
    m_sounds = settings.value(QStringLiteral("sounds")).toBool(true);
    const QString audioMode = settings.value(QStringLiteral("audioWhenDictating")).toString();
    m_audioWhenDictating = Kivi::playbackModeKey(Kivi::playbackModeFromString(audioMode));
    m_inputDevice = settings.value(QStringLiteral("inputDevice")).toString();
}

void Backend::applyShortcuts(const QJsonObject &event) {
    m_shortcuts = event.value(QStringLiteral("shortcuts")).toArray().toVariantList();
    m_shortcutsLoading = event.value(QStringLiteral("loading")).toBool(false);
    m_shortcutsError = event.value(QStringLiteral("error")).toString();
    m_shortcutsActiveCount = event.value(QStringLiteral("activeCount")).toInt(0);
    m_shortcutsActiveLimit = event.value(QStringLiteral("activeLimit")).toInt(0);
}

void Backend::applyMemory(const QJsonObject &event) {
    const QJsonObject forest = event.value(QStringLiteral("forest")).toObject();
    m_dictionaryTerms = Kivi::dictionaryTermsFromForest(forest);
    m_memoryItems = Kivi::memoryItemsFromForest(forest);
    m_memoryTombstones = Kivi::memoryTombstonesFromForest(forest);
    m_memoryLoading = event.value(QStringLiteral("loading")).toBool(false);
    m_memoryLoaded = event.value(QStringLiteral("loaded")).toBool(false);
    m_memoryError = event.value(QStringLiteral("error")).toString();
}

void Backend::applyStyles(const QJsonObject &event) {
    const QJsonObject snapshot = event.value(QStringLiteral("snapshot")).toObject();
    m_stylesLoaded = event.value(QStringLiteral("loaded")).toBool(false);
    m_stylesLoading = event.value(QStringLiteral("loading")).toBool(false);
    m_stylesError = event.value(QStringLiteral("error")).toString();
    m_stylesRomanize = snapshot.value(QStringLiteral("romanize")).toBool(true);
    m_stylesPersonas = Kivi::stylePersonasFromSnapshot(snapshot);
    m_stylesApps = Kivi::styleAppsFromSnapshot(snapshot);
    m_stylesEverywhereRules = Kivi::styleEverywhereRulesFromSnapshot(snapshot);
    m_stylesEverywhereRulesRevision = Kivi::styleEverywhereRulesRevisionFromSnapshot(snapshot);
    m_stylesUndoResetBundleId = event.value(QStringLiteral("undoResetBundleId")).toString();
    m_stylesUndoResetAvailable = event.value(QStringLiteral("undoResetAvailable")).toBool(false);
}

void Backend::applyPrivacy(const QJsonObject &event) {
    const QJsonObject state = event.value(QStringLiteral("state")).toObject();
    m_privacyLoaded = event.value(QStringLiteral("loaded")).toBool(false);
    m_privacyLoading = event.value(QStringLiteral("loading")).toBool(false);
    m_privacyError = event.value(QStringLiteral("error")).toString();
    m_privacyMode = state.value(QStringLiteral("privacyMode")).toBool(false);
    m_dataRetentionEnabled = state.value(QStringLiteral("dataRetentionEnabled")).toBool(true);
    m_zdrActive = state.value(QStringLiteral("zdrActive")).toBool(false);
    m_enforcedByOrg = state.value(QStringLiteral("enforcedByOrg")).toBool(false);
    m_orgTrainingOptOut = state.value(QStringLiteral("trainingOptOut")).toBool(false);
    m_orgEnforceZdr = state.value(QStringLiteral("enforceZdr")).toBool(false);
    m_orgRoleKnown = state.value(QStringLiteral("orgRoleKnown")).toBool(false);
    m_orgCanEdit = state.value(QStringLiteral("orgCanEdit")).toBool(false);
    m_orgPolicyKnown = state.value(QStringLiteral("orgPolicyKnown")).toBool(false);
    m_orgName = state.value(QStringLiteral("orgName")).toString();
    const QJsonObject pending = state.value(QStringLiteral("pendingDeletion")).toObject();
    m_privacyLocalWarning = event.value(QStringLiteral("localWarning")).toString();
    m_pendingDeletionId = pending.value(QStringLiteral("id")).toString();
    m_pendingDeletionPurgeAt = pending.value(QStringLiteral("purgeAt")).toString();
    const QJsonObject completed = state.value(QStringLiteral("latestCompletedDeletion")).toObject();
    m_latestCompletedDeletionAt = completed.value(QStringLiteral("completedAt")).toString();
}

QJsonObject Backend::currentSettings() const {
    return QJsonObject{
        {QStringLiteral("languageHint"), m_languageHint},
        {QStringLiteral("stylePreset"), m_stylePreset},
        {QStringLiteral("appearance"), m_appearance},
        {QStringLiteral("autoPaste"), m_autoPaste},
        {QStringLiteral("voiceSendEnabled"), m_voiceSendEnabled},
        {QStringLiteral("voiceSendTrigger"), m_voiceSendTrigger},
        {QStringLiteral("voiceSendAutoStop"), m_voiceSendAutoStop},
        {QStringLiteral("voiceSendPressEnter"), m_voiceSendPressEnter},
        {QStringLiteral("voiceSendAllowTerminals"), m_voiceSendAllowTerminals},
        {QStringLiteral("voiceSendAllowUnverifiedFocus"), m_voiceSendAllowUnverifiedFocus},
        {QStringLiteral("screenContext"), m_screenContext},
        {QStringLiteral("clipboardHistory"), m_clipboardHistory},
        {QStringLiteral("incognito"), m_incognito},
        {QStringLiteral("retainFailedTakeAudio"), m_retainFailedTakeAudio},
        {QStringLiteral("idleTimeoutSecs"), m_idleTimeoutSecs},
        {QStringLiteral("pillVisibility"), m_pillVisibility},
        {QStringLiteral("pillPosition"), m_pillPosition},
        {QStringLiteral("pillScale"), m_pillScale},
        {QStringLiteral("sounds"), m_sounds},
        {QStringLiteral("audioWhenDictating"), m_audioWhenDictating},
        {QStringLiteral("inputDevice"), m_inputDevice},
    };
}

int Backend::sendCommand(const QString &command, const QJsonObject &extra) {
    if (!m_connected) {
        m_error = tr("Kivi is not running.");
        emit changed();
        return -1;
    }
    ++m_nextId;
    QJsonObject object{{QStringLiteral("id"), m_nextId},
                       {QStringLiteral("requestId"), m_nextId},
                       {QStringLiteral("command"), command}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        object.insert(it.key(), it.value());
    if (extra.contains(QStringLiteral("id")))
        m_itemRequestIds.insert(extra.value(QStringLiteral("id")).toString(), m_nextId);
    m_socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
    m_socket.flush();
    return m_nextId;
}

void Backend::signInWithGoogle() {
    m_error.clear();
    emit changed();
    sendCommand(QStringLiteral("google_signin"));
}

void Backend::cancelGoogleSignIn() {
    m_error.clear();
    emit changed();
    sendCommand(QStringLiteral("google_cancel"));
}

void Backend::requestOtp(const QString &email) {
    m_error.clear();
    emit changed();
    sendCommand(QStringLiteral("otp_request"), {{QStringLiteral("email"), email}});
}

void Backend::submitOtp(const QString &code) {
    m_error.clear();
    emit changed();
    sendCommand(QStringLiteral("otp_verify"), {{QStringLiteral("code"), code}});
}

void Backend::signInWithPassword(const QString &email, const QString &password) {
    m_error.clear();
    emit changed();
    sendCommand(QStringLiteral("login_password"),
                {{QStringLiteral("email"), email}, {QStringLiteral("password"), password}});
}

void Backend::signOut() {
    sendCommand(QStringLiteral("sign_out"));
}

void Backend::startDictation() {
    sendCommand(QStringLiteral("start"));
}

void Backend::stopDictation() {
    sendCommand(QStringLiteral("stop"));
}

void Backend::cancelDictation() {
    sendCommand(QStringLiteral("cancel"));
}

void Backend::clearError() {
    sendCommand(QStringLiteral("clear_error"));
}

void Backend::setLanguageHint(const QString &code) {
    if (code == m_languageHint)
        return;
    m_languageHint = code;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setStylePreset(const QString &preset) {
    if (preset == m_stylePreset)
        return;
    m_stylePreset = preset;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setAppearance(const QString &appearance) {
    QString normalized = appearance.trimmed().toLower();
    if (normalized != QLatin1String("light") && normalized != QLatin1String("dark"))
        normalized = QStringLiteral("system");
    if (normalized == m_appearance)
        return;
    m_appearance = normalized;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setAutoPaste(bool on) {
    if (on == m_autoPaste)
        return;
    m_autoPaste = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendEnabled(bool on) {
    if (on == m_voiceSendEnabled)
        return;
    m_voiceSendEnabled = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendTrigger(const QString &trigger) {
    if (!Kivi::isValidVoiceSendTrigger(trigger)) {
        emit changed();
        return;
    }
    const QString normalized = Kivi::normalizeVoiceSendTrigger(trigger);
    if (normalized == m_voiceSendTrigger)
        return;
    m_voiceSendTrigger = normalized;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendAutoStop(bool on) {
    if (on == m_voiceSendAutoStop)
        return;
    m_voiceSendAutoStop = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendPressEnter(bool on) {
    if (on == m_voiceSendPressEnter)
        return;
    m_voiceSendPressEnter = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendAllowTerminals(bool on) {
    if (on == m_voiceSendAllowTerminals)
        return;
    m_voiceSendAllowTerminals = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setVoiceSendAllowUnverifiedFocus(bool on) {
    if (on == m_voiceSendAllowUnverifiedFocus)
        return;
    m_voiceSendAllowUnverifiedFocus = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setScreenContext(bool on) {
    if (on == m_screenContext)
        return;
    m_screenContext = on;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setClipboardHistory(bool on) {
    if (on == m_clipboardHistory)
        return;
    m_clipboardHistory = on;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::refreshAudioDevices() {
    m_audioDeviceQuery = std::make_unique<QObject>();
    listAudioInputDevices(m_audioDeviceQuery.get(), [this](std::optional<QList<AudioInputDevice>> inputs) {
        QVariantList devices;
        devices.append(QVariantMap{
            {QStringLiteral("name"), QString()},
            {QStringLiteral("label"), tr("System default")},
        });
        bool selectedFound = m_inputDevice.isEmpty();
        m_audioDevicesFailed = !inputs.has_value();
        for (const AudioInputDevice &device : inputs.value_or(QList<AudioInputDevice>())) {
            devices.append(QVariantMap{
                {QStringLiteral("name"), device.name},
                {QStringLiteral("label"), device.description.isEmpty() ? device.name : device.description},
            });
            if (device.name == m_inputDevice)
                selectedFound = true;
        }
        if (!selectedFound) {
            devices.append(QVariantMap{
                {QStringLiteral("name"), m_inputDevice},
                {QStringLiteral("label"), m_inputDevice},
            });
        }
        m_audioDevices = devices;
        emit audioDevicesChanged();
    });
}

void Backend::setIncognito(bool on) {
    if (on == m_incognito)
        return;
    m_incognito = on;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setRetainFailedTakeAudio(bool on) {
    if (on == m_retainFailedTakeAudio)
        return;
    m_retainFailedTakeAudio = on;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setIdleTimeoutSecs(int seconds) {
    const int bounded = qBound(30, seconds, 1800);
    if (bounded == m_idleTimeoutSecs)
        return;
    m_idleTimeoutSecs = bounded;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setPillVisibility(const QString &visibility) {
    QString normalized = visibility.trimmed().toLower();
    if (normalized != QLatin1String("auto") && normalized != QLatin1String("hide"))
        normalized = QStringLiteral("show");
    if (normalized == m_pillVisibility)
        return;
    m_pillVisibility = normalized;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setPillPosition(const QString &position) {
    const QString normalized = position.trimmed().toLower() == QLatin1String("top")
                                   ? QStringLiteral("top")
                                   : QStringLiteral("bottom");
    if (normalized == m_pillPosition)
        return;
    m_pillPosition = normalized;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setPillScale(double scale) {
    if (!qIsFinite(scale))
        return;
    const double bounded = qBound(0.8, qRound(scale * 100.0) / 100.0, 1.6);
    if (bounded == m_pillScale)
        return;
    m_pillScale = bounded;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setSounds(bool on) {
    if (on == m_sounds)
        return;
    m_sounds = on;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setAudioWhenDictating(const QString &mode) {
    const QString normalized = Kivi::playbackModeKey(Kivi::playbackModeFromString(mode));
    if (normalized == m_audioWhenDictating)
        return;
    m_audioWhenDictating = normalized;
    emit changed();
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::setInputDevice(const QString &device) {
    const QString trimmed = device.trimmed();
    if (trimmed == m_inputDevice)
        return;
    m_inputDevice = trimmed;
    sendCommand(QStringLiteral("settings_set"), {{QStringLiteral("settings"), currentSettings()}});
}

void Backend::refreshHistory() {
    QJsonObject arguments{{QStringLiteral("limit"), 200}};
    if (!m_historyQuery.isEmpty())
        arguments.insert(QStringLiteral("query"), m_historyQuery);
    sendCommand(QStringLiteral("history_list"), arguments);
}

void Backend::searchHistory(const QString &query) {
    m_historyQuery = query.trimmed();
    refreshHistory();
}

void Backend::deleteHistory(const QString &id) {
    sendCommand(QStringLiteral("history_delete"), {{QStringLiteral("id"), id}});
}

void Backend::clearHistory() {
    sendCommand(QStringLiteral("history_clear"));
}

void Backend::retryHistory(const QString &id) {
    if (id.isEmpty())
        return;
    sendCommand(QStringLiteral("take_retry"), {{QStringLiteral("id"), id}});
}

void Backend::retryAllFailed() {
    sendCommand(QStringLiteral("take_retry_all"));
}

void Backend::copyLast() {
    copyText(m_lastText);
}

void Backend::copyText(const QString &text) {
    if (text.isEmpty())
        return;
    if (m_connected && m_signedIn) {
        const int requestId = sendCommand(
            QStringLiteral("clipboard_copy"),
            {{QStringLiteral("text"), text}, {QStringLiteral("source"), QStringLiteral("kivi")}});
        if (requestId >= 0) {
            m_clipboardRequestIds.insert(requestId);
            return;
        }
    }
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void Backend::copyClip(const QString &text) {
    if (text.isEmpty())
        return;
    if (m_connected && m_signedIn) {
        const int requestId = sendCommand(QStringLiteral("clipboard_copy"), {{QStringLiteral("text"), text}});
        if (requestId >= 0) {
            m_clipboardRequestIds.insert(requestId);
            return;
        }
    }
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void Backend::refreshClipboard() {
    m_clipboardError.clear();
    if (!m_signedIn) {
        m_clipboardRows = QVariantList();
        m_clipboardCount = 0;
        m_clipboardEnabled = false;
        m_clipboardOwner.clear();
        m_clipboardLoading = false;
        emit clipboardChanged();
        return;
    }
    if (!m_connected) {
        m_clipboardLoading = false;
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    m_clipboardLoading = true;
    emit clipboardChanged();
    const int requestId = sendCommand(QStringLiteral("clipboard_get"));
    if (requestId < 0) {
        m_clipboardLoading = false;
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    m_clipboardRequestIds.insert(requestId);
}

void Backend::removeClipboardText(const QString &text) {
    if (text.isEmpty())
        return;
    m_clipboardError.clear();
    if (!m_signedIn) {
        m_clipboardError = tr("Sign in to manage clipboard history.");
        emit clipboardChanged();
        return;
    }
    if (!m_connected) {
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    const int requestId = sendCommand(QStringLiteral("clipboard_remove"), {{QStringLiteral("text"), text}});
    if (requestId < 0) {
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    m_clipboardRequestIds.insert(requestId);
}

void Backend::clearClipboard() {
    m_clipboardError.clear();
    if (!m_signedIn) {
        m_clipboardError = tr("Sign in to manage clipboard history.");
        emit clipboardChanged();
        return;
    }
    if (!m_connected) {
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    const int requestId = sendCommand(QStringLiteral("clipboard_clear"));
    if (requestId < 0) {
        m_clipboardError = tr("Kivi is not running.");
        emit clipboardChanged();
        return;
    }
    m_clipboardRequestIds.insert(requestId);
}

void Backend::refreshShortcuts() {
    m_shortcutsError.clear();
    if (!m_signedIn) {
        m_shortcutsLoading = false;
        m_shortcuts = QVariantList();
        m_shortcutsActiveCount = 0;
        m_shortcutsActiveLimit = 0;
        emit shortcutsChanged();
        return;
    }
    if (!m_connected) {
        m_shortcutsLoading = false;
        m_shortcutsError = tr("Kivi is not running.");
        emit shortcutsChanged();
        return;
    }
    m_shortcutsLoading = true;
    emit shortcutsChanged();
    m_shortcutRequestIds.insert(sendCommand(QStringLiteral("shortcuts_list"), {{QStringLiteral("limit"), 100}}));
}

int Backend::createShortcut(const QString &trigger, const QString &replacement, const QString &description) {
    m_shortcutsError.clear();
    if (!m_connected) {
        m_shortcutsError = tr("Kivi is not running.");
        emit shortcutsChanged();
        return -1;
    }
    m_shortcutsLoading = true;
    emit shortcutsChanged();
    const int requestId = sendCommand(QStringLiteral("shortcuts_create"), {
        {QStringLiteral("trigger"), trigger},
        {QStringLiteral("replacement"), replacement},
        {QStringLiteral("description"), description},
    });
    m_shortcutRequestIds.insert(requestId);
    return requestId;
}

int Backend::updateShortcut(const QString &id, const QString &trigger, const QString &replacement,
                            const QString &description) {
    m_shortcutsError.clear();
    if (!m_connected) {
        m_shortcutsError = tr("Kivi is not running.");
        emit shortcutsChanged();
        return -1;
    }
    m_shortcutsLoading = true;
    emit shortcutsChanged();
    const int requestId = sendCommand(QStringLiteral("shortcuts_update"), {
        {QStringLiteral("id"), id},
        {QStringLiteral("trigger"), trigger},
        {QStringLiteral("replacement"), replacement},
        {QStringLiteral("description"), description},
    });
    m_shortcutRequestIds.insert(requestId);
    return requestId;
}

void Backend::deleteShortcut(const QString &id) {
    m_shortcutsError.clear();
    if (!m_connected) {
        m_shortcutsError = tr("Kivi is not running.");
        emit shortcutsChanged();
        return;
    }
    m_shortcutsLoading = true;
    emit shortcutsChanged();
    m_shortcutRequestIds.insert(sendCommand(QStringLiteral("shortcuts_delete"), {{QStringLiteral("id"), id}}));
}

void Backend::refreshMemory() {
    m_memoryError.clear();
    if (!m_signedIn) {
        m_dictionaryTerms = QVariantList();
        m_memoryItems = QVariantList();
        m_memoryTombstones = QVariantList();
        m_memoryLoading = false;
        m_memoryLoaded = false;
        emit memoryChanged();
        return;
    }
    if (!m_connected) {
        m_memoryLoading = false;
        m_memoryError = tr("Kivi is not running.");
        emit memoryChanged();
        return;
    }
    m_memoryLoading = true;
    emit memoryChanged();
    m_memoryRequestIds.insert(sendCommand(QStringLiteral("memory_get")));
}

bool Backend::prepareMemoryMutation() {
    m_memoryError.clear();
    if (!m_signedIn || !m_connected) {
        m_memoryError = m_connected ? tr("Sign in to manage memory.") : tr("Kivi is not running.");
        emit memoryChanged();
        return false;
    }
    m_memoryLoading = true;
    emit memoryChanged();
    return true;
}

int Backend::createDictionaryTerm(const QString &word, const QString &description, const QString &category,
                                  const QString &heardForm) {
    if (!prepareMemoryMutation())
        return -1;
    const int requestId = sendCommand(QStringLiteral("memory_create"), {
        {QStringLiteral("canonicalWords"), word},
        {QStringLiteral("description"), description},
        {QStringLiteral("category"), category},
        {QStringLiteral("heardForm"), heardForm},
    });
    m_memoryRequestIds.insert(requestId);
    return requestId;
}

int Backend::updateDictionaryTerm(const QString &id, const QString &word, const QString &description,
                                  const QString &category) {
    if (!prepareMemoryMutation())
        return -1;
    const int requestId = sendCommand(QStringLiteral("memory_update"), {
        {QStringLiteral("id"), id},
        {QStringLiteral("canonicalWords"), word},
        {QStringLiteral("description"), description},
        {QStringLiteral("category"), category},
    });
    m_memoryRequestIds.insert(requestId);
    return requestId;
}

void Backend::deleteDictionaryTerm(const QString &id) {
    if (!prepareMemoryMutation())
        return;
    m_memoryRequestIds.insert(sendCommand(QStringLiteral("memory_delete"), {{QStringLiteral("id"), id}}));
}

int Backend::addDictionaryAlias(const QString &ownerId, const QString &heardForm) {
    if (!prepareMemoryMutation())
        return -1;
    const int requestId = sendCommand(QStringLiteral("memory_add_alias"), {
        {QStringLiteral("ownerId"), ownerId},
        {QStringLiteral("heardForm"), heardForm},
    });
    m_memoryRequestIds.insert(requestId);
    return requestId;
}

int Backend::removeDictionaryAlias(const QString &id) {
    if (!prepareMemoryMutation())
        return -1;
    const int requestId = sendCommand(QStringLiteral("memory_delete_alias"), {{QStringLiteral("id"), id}});
    m_memoryRequestIds.insert(requestId);
    return requestId;
}

void Backend::setMemoryLearning(const QString &id, bool enabled) {
    if (!prepareMemoryMutation())
        return;
    m_memoryRequestIds.insert(sendCommand(QStringLiteral("memory_set_learning"), {
        {QStringLiteral("id"), id},
        {QStringLiteral("learningEnabled"), enabled},
    }));
}

void Backend::restoreMemoryTombstone(const QString &id) {
    if (!prepareMemoryMutation())
        return;
    m_memoryRequestIds.insert(sendCommand(QStringLiteral("memory_restore"), {{QStringLiteral("id"), id}}));
}

bool Backend::preparePrivacyMutation() {
    m_privacyError.clear();
    if (!m_connected) {
        m_privacyError = tr("Kivi is not running.");
        emit privacyChanged();
        return false;
    }
    if (!m_signedIn) {
        m_privacyError = tr("Sign in to manage privacy and data.");
        emit privacyChanged();
        return false;
    }
    m_privacyLoading = true;
    emit privacyChanged();
    return true;
}

void Backend::refreshPrivacy() {
    m_privacyError.clear();
    if (!m_connected) {
        m_privacyLoaded = false;
        m_privacyLoading = false;
        m_privacyError = tr("Kivi is not running.");
        emit privacyChanged();
        return;
    }
    if (!m_signedIn) {
        applyPrivacy(QJsonObject{{QStringLiteral("event"), QStringLiteral("privacy")},
                                 {QStringLiteral("state"), QJsonObject()},
                                 {QStringLiteral("loaded"), false},
                                 {QStringLiteral("loading"), false},
                                 {QStringLiteral("error"), QString()}});
        emit privacyChanged();
        return;
    }
    m_privacyLoading = true;
    emit privacyChanged();
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_get")));
}

void Backend::setDataRetention(bool enabled) {
    if (!m_connected || !m_signedIn) {
        preparePrivacyMutation();
        return;
    }
    m_dataRetentionEnabled = enabled;
    m_zdrActive = m_orgEnforceZdr || (m_orgTrainingOptOut && !enabled);
    if (!preparePrivacyMutation())
        return;
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_set_retention"),
                                           {{QStringLiteral("enabled"), enabled}}));
}

void Backend::scheduleDeletion() {
    if (!preparePrivacyMutation())
        return;
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_schedule_deletion")));
}

void Backend::cancelDeletion() {
    if (!preparePrivacyMutation())
        return;
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_cancel_deletion")));
}

void Backend::setOrgTrainingOptOut(bool enabled) {
    if (!m_connected || !m_signedIn) {
        preparePrivacyMutation();
        return;
    }
    m_orgTrainingOptOut = enabled;
    m_zdrActive = m_orgEnforceZdr || (enabled && !m_dataRetentionEnabled);
    if (!preparePrivacyMutation())
        return;
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_set_org_policy"),
                                           {{QStringLiteral("privacyMode"), enabled}}));
}

void Backend::setOrgEnforceZdr(bool enabled) {
    if (!m_connected || !m_signedIn) {
        preparePrivacyMutation();
        return;
    }
    m_orgEnforceZdr = enabled;
    if (enabled)
        m_dataRetentionEnabled = false;
    m_zdrActive = enabled || (m_orgTrainingOptOut && !m_dataRetentionEnabled);
    if (!preparePrivacyMutation())
        return;
    m_privacyRequestIds.insert(sendCommand(QStringLiteral("privacy_set_org_policy"),
                                           {{QStringLiteral("enforceZdr"), enabled}}));
}

bool Backend::prepareStylesMutation() {
    m_stylesError.clear();
    if (!m_connected) {
        m_stylesError = tr("Kivi is not running.");
        emit stylesChanged();
        return false;
    }
    if (!m_signedIn) {
        m_stylesError = tr("Sign in to manage styles.");
        emit stylesChanged();
        return false;
    }
    m_stylesLoading = true;
    emit stylesChanged();
    return true;
}

void Backend::refreshUsage() {
    if (!m_connected) {
        m_planUsage.insert(QStringLiteral("loading"), false);
        m_planUsage.insert(QStringLiteral("error"), tr("Kivi is not running."));
        emit planUsageChanged();
        return;
    }
    if (!m_signedIn) {
        m_planUsage.clear();
        emit planUsageChanged();
        return;
    }
    m_planUsage.insert(QStringLiteral("loading"), true);
    m_planUsage.remove(QStringLiteral("error"));
    emit planUsageChanged();
    m_usageRequestIds.insert(sendCommand(QStringLiteral("usage_get"),
                                         {{QStringLiteral("retry"), false}}));
}

void Backend::refreshStyles() {
    m_stylesError.clear();
    if (!m_connected) {
        m_stylesLoaded = false;
        m_stylesLoading = false;
        m_stylesError = tr("Kivi is not running.");
        emit stylesChanged();
        return;
    }
    if (!m_signedIn) {
        applyStyles(QJsonObject{{QStringLiteral("event"), QStringLiteral("styles")},
                                {QStringLiteral("snapshot"), QJsonObject()},
                                {QStringLiteral("loaded"), false},
                                {QStringLiteral("loading"), false},
                                {QStringLiteral("error"), QString()}});
        emit stylesChanged();
        return;
    }
    m_stylesLoading = true;
    emit stylesChanged();
    m_stylesRequestIds.insert(sendCommand(QStringLiteral("styles_get")));
}

void Backend::setRomanize(bool enabled) {
    if (!m_connected || !m_signedIn) {
        prepareStylesMutation();
        return;
    }
    m_stylesRomanize = enabled;
    if (!prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(sendCommand(QStringLiteral("styles_set_romanize"),
                                          {{QStringLiteral("enabled"), enabled}}));
}

void Backend::setStylePersonaCard(const QString &slug, const QString &card) {
    if (!prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(sendCommand(QStringLiteral("styles_set_persona_card"),
                                          {{QStringLiteral("slug"), slug}, {QStringLiteral("card"), card}}));
}

void Backend::assignStyleApp(const QString &bundleId, const QString &personaSlug,
                             const QString &expectedPersonaSlug) {
    if (!prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(sendCommand(QStringLiteral("styles_assign_app"),
                                          {{QStringLiteral("bundleId"), bundleId},
                                           {QStringLiteral("personaSlug"), personaSlug},
                                           {QStringLiteral("expectedPersonaSlug"), expectedPersonaSlug}}));
}

bool Backend::styleRuleScopeState(const QString &scope, const QString &scopeId, QVariantList *rules,
                                  int *revision) const {
    const QString normalized = Kivi::normalizeStyleRuleScope(scope);
    *rules = QVariantList();
    *revision = 0;
    if (normalized == QLatin1String("everywhere")) {
        *rules = m_stylesEverywhereRules;
        *revision = m_stylesEverywhereRulesRevision;
        return true;
    }
    if (normalized == QLatin1String("persona")) {
        const QString slug = Kivi::normalizeStylePersonaSlug(scopeId);
        for (const QVariant &value : m_stylesPersonas) {
            const QVariantMap persona = value.toMap();
            if (persona.value(QStringLiteral("slug")).toString() != slug)
                continue;
            *rules = persona.value(QStringLiteral("rules")).toList();
            *revision = persona.value(QStringLiteral("rulesRevision")).toInt();
            return true;
        }
        return false;
    }
    if (normalized == QLatin1String("app")) {
        for (const QVariant &value : m_stylesApps) {
            const QVariantMap app = value.toMap();
            if (app.value(QStringLiteral("bundleId")).toString().compare(scopeId, Qt::CaseInsensitive) != 0)
                continue;
            *rules = app.value(QStringLiteral("rules")).toList();
            *revision = app.value(QStringLiteral("rulesRevision")).toInt();
            return true;
        }
        return false;
    }
    return false;
}

QJsonArray Backend::styleRuleInputsFrom(const QVariantList &rules) const {
    QJsonArray inputs;
    for (const QVariant &value : rules) {
        const QVariantMap rule = value.toMap();
        QJsonObject entry{{QStringLiteral("text"), rule.value(QStringLiteral("text")).toString()}};
        const QString id = rule.value(QStringLiteral("id")).toString();
        if (!id.isEmpty())
            entry.insert(QStringLiteral("id"), id);
        const QString suggestionId = rule.value(QStringLiteral("suggestionId")).toString();
        if (!suggestionId.isEmpty())
            entry.insert(QStringLiteral("suggestionId"), suggestionId);
        inputs.append(entry);
    }
    return inputs;
}

void Backend::saveStyleRules(const QString &scope, const QString &scopeId, const QJsonArray &rules, int revision,
                             const QJsonValue &excludedRuleIds) {
    const QString normalized = Kivi::normalizeStyleRuleScope(scope);
    QJsonObject extra{
        {QStringLiteral("rules"), rules},
        {QStringLiteral("baseRevision"), revision},
        {QStringLiteral("scope"), normalized},
    };
    if (normalized == QLatin1String("persona"))
        extra.insert(QStringLiteral("scopePersonaSlug"), Kivi::normalizeStylePersonaSlug(scopeId));
    else if (normalized == QLatin1String("app")) {
        extra.insert(QStringLiteral("scopeBundleId"), scopeId);
        if (excludedRuleIds.isArray())
            extra.insert(QStringLiteral("excludedRuleIds"), excludedRuleIds.toArray());
    }
    m_stylesRequestIds.insert(sendCommand(QStringLiteral("styles_save_rules"), extra));
}

void Backend::setStyleAppTone(const QString &bundleId, const QString &personaSlug, const QString &card) {
    if (bundleId.trimmed().isEmpty() || personaSlug.trimmed().isEmpty())
        return;
    if (!prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(sendCommand(
        QStringLiteral("styles_set_app_tone"),
        {{QStringLiteral("bundleId"), bundleId},
         {QStringLiteral("personaSlug"), Kivi::normalizeStylePersonaSlug(personaSlug)},
         {QStringLiteral("card"), Kivi::normalizeStyleCard(card)}}));
}

void Backend::resetStyleApp(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(
        sendCommand(QStringLiteral("styles_reset_app"), {{QStringLiteral("bundleId"), bundleId}}));
}

void Backend::undoStyleAppReset(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(
        sendCommand(QStringLiteral("styles_undo_app_reset"), {{QStringLiteral("bundleId"), bundleId}}));
}

void Backend::applyStyleAppToStyle(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareStylesMutation())
        return;
    m_stylesRequestIds.insert(
        sendCommand(QStringLiteral("styles_apply_app_to_style"), {{QStringLiteral("bundleId"), bundleId}}));
}

void Backend::addStyleRule(const QString &text) {
    addScopedStyleRule(QStringLiteral("everywhere"), QString(), text);
}

void Backend::removeStyleRule(const QString &id) {
    removeScopedStyleRule(QStringLiteral("everywhere"), QString(), id);
}

void Backend::addScopedStyleRule(const QString &scope, const QString &scopeId, const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    QVariantList rules;
    int revision = 0;
    if (!styleRuleScopeState(scope, scopeId, &rules, &revision))
        return;
    if (rules.size() >= 6)
        return;
    if (!prepareStylesMutation())
        return;
    QJsonArray inputs = styleRuleInputsFrom(rules);
    inputs.append(QJsonObject{{QStringLiteral("text"), trimmed}});
    saveStyleRules(scope, scopeId, inputs, revision);
}

void Backend::removeScopedStyleRule(const QString &scope, const QString &scopeId, const QString &id) {
    if (id.isEmpty())
        return;
    QVariantList rules;
    int revision = 0;
    if (!styleRuleScopeState(scope, scopeId, &rules, &revision))
        return;
    if (!prepareStylesMutation())
        return;
    QJsonArray inputs;
    for (const QVariant &value : rules) {
        const QVariantMap rule = value.toMap();
        if (rule.value(QStringLiteral("id")).toString() == id)
            continue;
        QJsonObject entry{{QStringLiteral("text"), rule.value(QStringLiteral("text")).toString()}};
        if (!rule.value(QStringLiteral("id")).toString().isEmpty())
            entry.insert(QStringLiteral("id"), rule.value(QStringLiteral("id")).toString());
        if (!rule.value(QStringLiteral("suggestionId")).toString().isEmpty())
            entry.insert(QStringLiteral("suggestionId"), rule.value(QStringLiteral("suggestionId")).toString());
        inputs.append(entry);
    }
    saveStyleRules(scope, scopeId, inputs, revision);
}

void Backend::setStyleInheritedRule(const QString &bundleId, const QString &ruleId, bool enabled) {
    if (bundleId.trimmed().isEmpty() || ruleId.isEmpty())
        return;
    const QVariantMap app = [&] {
        for (const QVariant &value : m_stylesApps) {
            const QVariantMap candidate = value.toMap();
            if (candidate.value(QStringLiteral("bundleId")).toString().compare(bundleId, Qt::CaseInsensitive) == 0)
                return candidate;
        }
        return QVariantMap();
    }();
    if (app.isEmpty())
        return;
    const QVariantList rules = app.value(QStringLiteral("rules")).toList();
    const int revision = app.value(QStringLiteral("rulesRevision")).toInt();
    const QVariantList currentExcluded = app.value(QStringLiteral("excludedRuleIds")).toList();
    QJsonArray excluded;
    for (const QVariant &value : currentExcluded) {
        const QString id = value.toString();
        if (id == ruleId)
            continue;
        excluded.append(id);
    }
    if (!enabled)
        excluded.append(ruleId);
    if (!prepareStylesMutation())
        return;
    saveStyleRules(QStringLiteral("app"), bundleId, styleRuleInputsFrom(rules), revision, QJsonValue(excluded));
}
