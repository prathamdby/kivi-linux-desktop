#pragma once

#include "core/timings.h"

#include <QByteArray>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocalSocket>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

// QML-facing client for the background daemon. It holds no product state of
// its own: every change arrives as a state or history event over the socket.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool serviceFailed READ serviceFailed NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString partialText READ partialText NOTIFY changed)
    Q_PROPERTY(QString lastText READ lastText NOTIFY changed)
    Q_PROPERTY(QString lastRaw READ lastRaw NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool otpSent READ otpSent NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool oauthPending READ oauthPending NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QString languageHint READ languageHint NOTIFY changed)
    Q_PROPERTY(QString stylePreset READ stylePreset NOTIFY changed)
    Q_PROPERTY(QString appearance READ appearance NOTIFY changed)
    Q_PROPERTY(bool autoPaste READ autoPaste NOTIFY changed)
    Q_PROPERTY(bool voiceSendEnabled READ voiceSendEnabled NOTIFY changed)
    Q_PROPERTY(QString voiceSendTrigger READ voiceSendTrigger NOTIFY changed)
    Q_PROPERTY(bool voiceSendAutoStop READ voiceSendAutoStop NOTIFY changed)
    Q_PROPERTY(bool voiceSendPressEnter READ voiceSendPressEnter NOTIFY changed)
    Q_PROPERTY(bool voiceSendAllowTerminals READ voiceSendAllowTerminals NOTIFY changed)
    Q_PROPERTY(bool voiceSendAllowUnverifiedFocus READ voiceSendAllowUnverifiedFocus NOTIFY changed)
    Q_PROPERTY(bool screenContext READ screenContext NOTIFY changed)
    Q_PROPERTY(bool clipboardHistory READ clipboardHistory NOTIFY changed)
    Q_PROPERTY(bool incognito READ incognito NOTIFY changed)
    Q_PROPERTY(bool retainFailedTakeAudio READ retainFailedTakeAudio NOTIFY changed)
    Q_PROPERTY(QString outputWarning READ outputWarning NOTIFY changed)
    Q_PROPERTY(QString lastTakeStatus READ lastTakeStatus NOTIFY changed)
    Q_PROPERTY(bool lastTakeRetryable READ lastTakeRetryable NOTIFY changed)
    Q_PROPERTY(QString lastTakeId READ lastTakeId NOTIFY changed)
    Q_PROPERTY(bool retrying READ retrying NOTIFY changed)
    Q_PROPERTY(QVariantList clipboardRows READ clipboardRows NOTIFY clipboardChanged)
    Q_PROPERTY(int clipboardCount READ clipboardCount NOTIFY clipboardChanged)
    Q_PROPERTY(bool clipboardEnabled READ clipboardEnabled NOTIFY clipboardChanged)
    Q_PROPERTY(QString clipboardOwner READ clipboardOwner NOTIFY clipboardChanged)
    Q_PROPERTY(QString clipboardError READ clipboardError NOTIFY clipboardChanged)
    Q_PROPERTY(bool clipboardLoading READ clipboardLoading NOTIFY clipboardChanged)
    Q_PROPERTY(int idleTimeoutSecs READ idleTimeoutSecs NOTIFY changed)
    Q_PROPERTY(QString pillVisibility READ pillVisibility NOTIFY changed)
    Q_PROPERTY(QString pillPosition READ pillPosition NOTIFY changed)
    Q_PROPERTY(double pillScale READ pillScale NOTIFY changed)
    Q_PROPERTY(bool sounds READ sounds NOTIFY changed)
    Q_PROPERTY(QString audioWhenDictating READ audioWhenDictating NOTIFY changed)
    Q_PROPERTY(double micLevel READ micLevel NOTIFY micLevelChanged)
    Q_PROPERTY(QString inputDevice READ inputDevice NOTIFY changed)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)
    Q_PROPERTY(bool audioDevicesFailed READ audioDevicesFailed NOTIFY audioDevicesChanged)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(bool shortcutsLoading READ shortcutsLoading NOTIFY shortcutsChanged)
    Q_PROPERTY(QString shortcutsError READ shortcutsError NOTIFY shortcutsChanged)
    Q_PROPERTY(int shortcutsActiveCount READ shortcutsActiveCount NOTIFY shortcutsChanged)
    Q_PROPERTY(int shortcutsActiveLimit READ shortcutsActiveLimit NOTIFY shortcutsChanged)
    Q_PROPERTY(QVariantList dictionaryTerms READ dictionaryTerms NOTIFY memoryChanged)
    Q_PROPERTY(QVariantList memoryItems READ memoryItems NOTIFY memoryChanged)
    Q_PROPERTY(QVariantList memoryTombstones READ memoryTombstones NOTIFY memoryChanged)
    Q_PROPERTY(bool memoryLoading READ memoryLoading NOTIFY memoryChanged)
    Q_PROPERTY(bool memoryLoaded READ memoryLoaded NOTIFY memoryChanged)
    Q_PROPERTY(QString memoryError READ memoryError NOTIFY memoryChanged)
    Q_PROPERTY(bool privacyLoaded READ privacyLoaded NOTIFY privacyChanged)
    Q_PROPERTY(bool privacyLoading READ privacyLoading NOTIFY privacyChanged)
    Q_PROPERTY(QString privacyError READ privacyError NOTIFY privacyChanged)
    Q_PROPERTY(QString privacyLocalWarning READ privacyLocalWarning NOTIFY privacyChanged)
    Q_PROPERTY(bool privacyMode READ privacyMode NOTIFY privacyChanged)
    Q_PROPERTY(bool dataRetentionEnabled READ dataRetentionEnabled NOTIFY privacyChanged)
    Q_PROPERTY(bool zdrActive READ zdrActive NOTIFY privacyChanged)
    Q_PROPERTY(bool enforcedByOrg READ enforcedByOrg NOTIFY privacyChanged)
    Q_PROPERTY(bool orgTrainingOptOut READ orgTrainingOptOut NOTIFY privacyChanged)
    Q_PROPERTY(bool orgEnforceZdr READ orgEnforceZdr NOTIFY privacyChanged)
    Q_PROPERTY(bool orgRoleKnown READ orgRoleKnown NOTIFY privacyChanged)
    Q_PROPERTY(bool orgCanEdit READ orgCanEdit NOTIFY privacyChanged)
    Q_PROPERTY(bool orgPolicyKnown READ orgPolicyKnown NOTIFY privacyChanged)
    Q_PROPERTY(QString orgName READ orgName NOTIFY privacyChanged)
    Q_PROPERTY(QString pendingDeletionId READ pendingDeletionId NOTIFY privacyChanged)
    Q_PROPERTY(QString pendingDeletionPurgeAt READ pendingDeletionPurgeAt NOTIFY privacyChanged)
    Q_PROPERTY(QString latestCompletedDeletionAt READ latestCompletedDeletionAt NOTIFY privacyChanged)
    Q_PROPERTY(bool stylesLoaded READ stylesLoaded NOTIFY stylesChanged)
    Q_PROPERTY(bool stylesLoading READ stylesLoading NOTIFY stylesChanged)
    Q_PROPERTY(QString stylesError READ stylesError NOTIFY stylesChanged)
    Q_PROPERTY(bool stylesRomanize READ stylesRomanize NOTIFY stylesChanged)
    Q_PROPERTY(QVariantList stylesPersonas READ stylesPersonas NOTIFY stylesChanged)
    Q_PROPERTY(QVariantList stylesApps READ stylesApps NOTIFY stylesChanged)
    Q_PROPERTY(QVariantList stylesEverywhereRules READ stylesEverywhereRules NOTIFY stylesChanged)
    Q_PROPERTY(int stylesEverywhereRulesRevision READ stylesEverywhereRulesRevision NOTIFY stylesChanged)
    Q_PROPERTY(QString stylesUndoResetBundleId READ stylesUndoResetBundleId NOTIFY stylesChanged)
    Q_PROPERTY(bool stylesUndoResetAvailable READ stylesUndoResetAvailable NOTIFY stylesChanged)
    Q_PROPERTY(QVariantMap planUsage READ planUsage NOTIFY planUsageChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;

    bool connected() const { return m_connected; }
    bool serviceFailed() const { return !m_connected && (m_startRefused || m_starts > 1); }
    // Starts the service with `start` whenever it is not there, waiting `retryMs`
    // after the first try and longer after each one that does not last.
    void keepServiceRunning(std::function<bool()> start, int retryMs = Kivi::kTimings.ipc.serviceRestart);
    bool signedIn() const { return m_signedIn; }
    QString email() const { return m_email; }
    QString name() const { return m_name; }
    QString phase() const { return m_phase; }
    QString partialText() const { return m_partialText; }
    QString lastText() const { return m_lastText; }
    QString lastRaw() const { return m_lastRaw; }
    QString error() const { return m_error; }
    bool otpSent() const { return m_otpSent; }
    bool busy() const { return m_busy; }
    bool oauthPending() const { return m_oauthPending; }
    QVariantList history() const { return m_history; }
    QString languageHint() const { return m_languageHint; }
    QString stylePreset() const { return m_stylePreset; }
    QString appearance() const { return m_appearance; }
    bool autoPaste() const { return m_autoPaste; }
    bool voiceSendEnabled() const { return m_voiceSendEnabled; }
    QString voiceSendTrigger() const { return m_voiceSendTrigger; }
    bool voiceSendAutoStop() const { return m_voiceSendAutoStop; }
    bool voiceSendPressEnter() const { return m_voiceSendPressEnter; }
    bool voiceSendAllowTerminals() const { return m_voiceSendAllowTerminals; }
    bool voiceSendAllowUnverifiedFocus() const { return m_voiceSendAllowUnverifiedFocus; }
    bool screenContext() const { return m_screenContext; }
    bool clipboardHistory() const { return m_clipboardHistory; }
    bool incognito() const { return m_incognito; }
    bool retainFailedTakeAudio() const { return m_retainFailedTakeAudio; }
    QString outputWarning() const { return m_outputWarning; }
    QString lastTakeStatus() const { return m_lastTakeStatus; }
    bool lastTakeRetryable() const { return m_lastTakeRetryable; }
    QString lastTakeId() const { return m_lastTakeId; }
    bool retrying() const { return m_retrying; }
    QVariantList clipboardRows() const { return m_clipboardRows; }
    int clipboardCount() const { return m_clipboardCount; }
    bool clipboardEnabled() const { return m_clipboardEnabled; }
    QString clipboardOwner() const { return m_clipboardOwner; }
    QString clipboardError() const { return m_clipboardError; }
    bool clipboardLoading() const { return m_clipboardLoading; }
    int idleTimeoutSecs() const { return m_idleTimeoutSecs; }
    QString pillVisibility() const { return m_pillVisibility; }
    QString pillPosition() const { return m_pillPosition; }
    double pillScale() const { return m_pillScale; }
    bool sounds() const { return m_sounds; }
    QString audioWhenDictating() const { return m_audioWhenDictating; }
    double micLevel() const { return m_micLevel; }
    QString inputDevice() const { return m_inputDevice; }
    QVariantList audioDevices() const { return m_audioDevices; }
    bool audioDevicesFailed() const { return m_audioDevicesFailed; }
    QVariantList shortcuts() const { return m_shortcuts; }
    bool shortcutsLoading() const { return m_shortcutsLoading; }
    QString shortcutsError() const { return m_shortcutsError; }
    int shortcutsActiveCount() const { return m_shortcutsActiveCount; }
    int shortcutsActiveLimit() const { return m_shortcutsActiveLimit; }
    QVariantList dictionaryTerms() const { return m_dictionaryTerms; }
    QVariantList memoryItems() const { return m_memoryItems; }
    QVariantList memoryTombstones() const { return m_memoryTombstones; }
    bool memoryLoading() const { return m_memoryLoading; }
    bool memoryLoaded() const { return m_memoryLoaded; }
    QString memoryError() const { return m_memoryError; }
    bool privacyLoaded() const { return m_privacyLoaded; }
    bool privacyLoading() const { return m_privacyLoading; }
    QString privacyError() const { return m_privacyError; }
    QString privacyLocalWarning() const { return m_privacyLocalWarning; }
    bool privacyMode() const { return m_privacyMode; }
    bool dataRetentionEnabled() const { return m_dataRetentionEnabled; }
    bool zdrActive() const { return m_zdrActive; }
    bool enforcedByOrg() const { return m_enforcedByOrg; }
    bool orgTrainingOptOut() const { return m_orgTrainingOptOut; }
    bool orgEnforceZdr() const { return m_orgEnforceZdr; }
    bool orgRoleKnown() const { return m_orgRoleKnown; }
    bool orgCanEdit() const { return m_orgCanEdit; }
    bool orgPolicyKnown() const { return m_orgPolicyKnown; }
    QString orgName() const { return m_orgName; }
    QString pendingDeletionId() const { return m_pendingDeletionId; }
    QString pendingDeletionPurgeAt() const { return m_pendingDeletionPurgeAt; }
    QString latestCompletedDeletionAt() const { return m_latestCompletedDeletionAt; }
    bool stylesLoaded() const { return m_stylesLoaded; }
    bool stylesLoading() const { return m_stylesLoading; }
    QString stylesError() const { return m_stylesError; }
    bool stylesRomanize() const { return m_stylesRomanize; }
    QVariantList stylesPersonas() const { return m_stylesPersonas; }
    QVariantList stylesApps() const { return m_stylesApps; }
    QVariantList stylesEverywhereRules() const { return m_stylesEverywhereRules; }
    int stylesEverywhereRulesRevision() const { return m_stylesEverywhereRulesRevision; }
    QString stylesUndoResetBundleId() const { return m_stylesUndoResetBundleId; }
    bool stylesUndoResetAvailable() const { return m_stylesUndoResetAvailable; }
    QVariantMap planUsage() const { return m_planUsage; }

    Q_INVOKABLE void connectToDaemon();
    Q_INVOKABLE void signInWithGoogle();
    Q_INVOKABLE void cancelGoogleSignIn();
    Q_INVOKABLE void requestOtp(const QString &email);
    Q_INVOKABLE void submitOtp(const QString &code);
    Q_INVOKABLE void signInWithPassword(const QString &email, const QString &password);
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void startDictation();
    Q_INVOKABLE void stopDictation();
    Q_INVOKABLE void cancelDictation();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void setLanguageHint(const QString &code);
    Q_INVOKABLE void setStylePreset(const QString &preset);
    Q_INVOKABLE void setAppearance(const QString &appearance);
    Q_INVOKABLE void setAutoPaste(bool on);
    Q_INVOKABLE void setVoiceSendEnabled(bool on);
    Q_INVOKABLE void setVoiceSendTrigger(const QString &trigger);
    Q_INVOKABLE void setVoiceSendAutoStop(bool on);
    Q_INVOKABLE void setVoiceSendPressEnter(bool on);
    Q_INVOKABLE void setVoiceSendAllowTerminals(bool on);
    Q_INVOKABLE void setVoiceSendAllowUnverifiedFocus(bool on);
    Q_INVOKABLE void setScreenContext(bool on);
    Q_INVOKABLE void setClipboardHistory(bool on);
    Q_INVOKABLE void setIncognito(bool on);
    Q_INVOKABLE void setRetainFailedTakeAudio(bool on);
    Q_INVOKABLE void setIdleTimeoutSecs(int seconds);
    Q_INVOKABLE void setPillVisibility(const QString &visibility);
    Q_INVOKABLE void setPillPosition(const QString &position);
    Q_INVOKABLE void setPillScale(double scale);
    Q_INVOKABLE void setSounds(bool on);
    Q_INVOKABLE void setAudioWhenDictating(const QString &mode);
    Q_INVOKABLE void setInputDevice(const QString &device);
    Q_INVOKABLE void refreshAudioDevices();
    Q_INVOKABLE void refreshHistory();
    Q_INVOKABLE void searchHistory(const QString &query);
    Q_INVOKABLE void deleteHistory(const QString &id);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void retryHistory(const QString &id);
    Q_INVOKABLE void retryAllFailed();
    Q_INVOKABLE void copyLast();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void copyClip(const QString &text);
    Q_INVOKABLE void refreshClipboard();
    Q_INVOKABLE void removeClipboardText(const QString &text);
    Q_INVOKABLE void clearClipboard();
    Q_INVOKABLE void refreshShortcuts();
    Q_INVOKABLE int createShortcut(const QString &trigger, const QString &replacement, const QString &description);
    Q_INVOKABLE int updateShortcut(const QString &id, const QString &trigger, const QString &replacement,
                                   const QString &description);
    Q_INVOKABLE void deleteShortcut(const QString &id);
    Q_INVOKABLE void refreshMemory();
    Q_INVOKABLE int createDictionaryTerm(const QString &word, const QString &description,
                                         const QString &category, const QString &heardForm = QString());
    Q_INVOKABLE int updateDictionaryTerm(const QString &id, const QString &word, const QString &description,
                                         const QString &category);
    Q_INVOKABLE void deleteDictionaryTerm(const QString &id);
    Q_INVOKABLE int addDictionaryAlias(const QString &ownerId, const QString &heardForm);
    Q_INVOKABLE int removeDictionaryAlias(const QString &id);
    Q_INVOKABLE void setMemoryLearning(const QString &id, bool enabled);
    Q_INVOKABLE void restoreMemoryTombstone(const QString &id);
    Q_INVOKABLE void refreshPrivacy();
    Q_INVOKABLE void setDataRetention(bool enabled);
    Q_INVOKABLE void scheduleDeletion();
    Q_INVOKABLE void cancelDeletion();
    Q_INVOKABLE void setOrgTrainingOptOut(bool enabled);
    Q_INVOKABLE void setOrgEnforceZdr(bool enabled);
    Q_INVOKABLE void refreshStyles();
    Q_INVOKABLE void refreshUsage();
    Q_INVOKABLE void setRomanize(bool enabled);
    Q_INVOKABLE void setStylePersonaCard(const QString &slug, const QString &card);
    Q_INVOKABLE void assignStyleApp(const QString &bundleId, const QString &personaSlug,
                                    const QString &expectedPersonaSlug);
    Q_INVOKABLE void setStyleAppTone(const QString &bundleId, const QString &personaSlug, const QString &card);
    Q_INVOKABLE void resetStyleApp(const QString &bundleId);
    Q_INVOKABLE void undoStyleAppReset(const QString &bundleId);
    Q_INVOKABLE void applyStyleAppToStyle(const QString &bundleId);
    Q_INVOKABLE void addStyleRule(const QString &text);
    Q_INVOKABLE void removeStyleRule(const QString &id);
    Q_INVOKABLE void addScopedStyleRule(const QString &scope, const QString &scopeId, const QString &text);
    Q_INVOKABLE void removeScopedStyleRule(const QString &scope, const QString &scopeId, const QString &id);
    Q_INVOKABLE void setStyleInheritedRule(const QString &bundleId, const QString &ruleId, bool enabled);

signals:
    void changed();
    void historyChanged();
    void clipboardChanged();
    void audioDevicesChanged();
    void requestFinished(int requestId, bool ok);
    void shortcutsChanged();
    void memoryChanged();
    void micLevelChanged();
    void privacyChanged();
    void stylesChanged();
    void planUsageChanged();

private:
    int sendCommand(const QString &command, const QJsonObject &extra = {});
    int longestWaitMs() const { return m_retryMs * Kivi::kTimings.ipc.serviceRestartLongestFactor; }
    void startService();
    void onDisconnected();
    void onReadyRead();
    void applyState(const QJsonObject &state);
    void applyClipboard(const QJsonObject &event);
    void applyShortcuts(const QJsonObject &event);
    void applyMemory(const QJsonObject &event);
    bool prepareMemoryMutation();
    void applyPrivacy(const QJsonObject &event);
    bool preparePrivacyMutation();
    void applyStyles(const QJsonObject &event);
    void applyUsage(const QJsonObject &event);
    bool prepareStylesMutation();
    bool styleRuleScopeState(const QString &scope, const QString &scopeId, QVariantList *rules, int *revision) const;
    QJsonArray styleRuleInputsFrom(const QVariantList &rules) const;
    void saveStyleRules(const QString &scope, const QString &scopeId, const QJsonArray &rules, int revision,
                        const QJsonValue &excludedRuleIds = QJsonValue());
    QJsonObject currentSettings() const;

    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_reconnect;
    std::function<bool()> m_startService;
    QDeadlineTimer m_nextStart;
    QElapsedTimer m_connectedFor;
    int m_retryMs = 0;
    int m_starts = 0;
    bool m_startRefused = false;
    int m_nextId = 0;
    // A daemon still running from before requestId answers item commands with the item id.
    QHash<QString, int> m_itemRequestIds;
    bool m_wantsConnection = false;
    bool m_connected = false;
    bool m_signedIn = false;
    QString m_email;
    QString m_name;
    QString m_phase = QStringLiteral("idle");
    QString m_partialText;
    QString m_lastText;
    QString m_lastRaw;
    QString m_error;
    bool m_otpSent = false;
    bool m_busy = false;
    bool m_oauthPending = false;
    QVariantList m_history;
    QString m_languageHint;
    QString m_stylePreset;
    QString m_appearance = QStringLiteral("system");
    bool m_autoPaste = true;
    bool m_voiceSendEnabled = false;
    QString m_voiceSendTrigger = QStringLiteral("send");
    bool m_voiceSendAutoStop = true;
    bool m_voiceSendPressEnter = true;
    bool m_voiceSendAllowTerminals = false;
    bool m_voiceSendAllowUnverifiedFocus = false;
    bool m_screenContext = false;
    bool m_clipboardHistory = false;
    bool m_incognito = false;
    bool m_retainFailedTakeAudio = true;
    QString m_outputWarning;
    QString m_lastTakeStatus;
    bool m_lastTakeRetryable = false;
    QString m_lastTakeId;
    bool m_retrying = false;
    int m_idleTimeoutSecs = 180;
    QString m_pillVisibility = QStringLiteral("show");
    QString m_pillPosition = QStringLiteral("bottom");
    double m_pillScale = 1.3;
    bool m_sounds = true;
    QString m_audioWhenDictating = QStringLiteral("keepPlaying");
    double m_micLevel = 0.0;
    QString m_inputDevice;
    QString m_historyQuery;
    QVariantList m_clipboardRows;
    int m_clipboardCount = 0;
    bool m_clipboardEnabled = false;
    QString m_clipboardOwner;
    QString m_clipboardError;
    bool m_clipboardLoading = false;
    QSet<int> m_clipboardRequestIds;
    QVariantList m_audioDevices;
    bool m_audioDevicesFailed = false;
    std::unique_ptr<QObject> m_audioDeviceQuery;
    QVariantList m_shortcuts;
    bool m_shortcutsLoading = false;
    QString m_shortcutsError;
    int m_shortcutsActiveCount = 0;
    int m_shortcutsActiveLimit = 0;
    QSet<int> m_shortcutRequestIds;
    QVariantList m_dictionaryTerms;
    QVariantList m_memoryItems;
    QVariantList m_memoryTombstones;
    bool m_memoryLoading = false;
    bool m_memoryLoaded = false;
    QString m_memoryError;
    QSet<int> m_memoryRequestIds;
    bool m_privacyLoaded = false;
    bool m_privacyLoading = false;
    QString m_privacyError;
    QString m_privacyLocalWarning;
    bool m_privacyMode = false;
    bool m_dataRetentionEnabled = true;
    bool m_zdrActive = false;
    bool m_enforcedByOrg = false;
    bool m_orgTrainingOptOut = false;
    bool m_orgEnforceZdr = false;
    bool m_orgRoleKnown = false;
    bool m_orgCanEdit = false;
    bool m_orgPolicyKnown = false;
    QString m_orgName;
    QString m_pendingDeletionId;
    QString m_pendingDeletionPurgeAt;
    QString m_latestCompletedDeletionAt;
    QSet<int> m_privacyRequestIds;
    bool m_stylesLoaded = false;
    bool m_stylesLoading = false;
    QString m_stylesError;
    QVariantMap m_planUsage;
    QSet<int> m_usageRequestIds;
    bool m_stylesRomanize = true;
    QVariantList m_stylesPersonas;
    QVariantList m_stylesApps;
    QVariantList m_stylesEverywhereRules;
    int m_stylesEverywhereRulesRevision = 0;
    QString m_stylesUndoResetBundleId;
    bool m_stylesUndoResetAvailable = false;
    QSet<int> m_stylesRequestIds;
};
