#pragma once

#include "store/deletion.h"
#include "desktop/platform.h"
#include "store/settings.h"
#include "account/usage.h"
#include "take/voicetrigger.h"

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <memory>

struct DictationConfig;
struct TakeRecord;
class AuthClient;
class CuePlayer;
class DictationSession;
class HistoryStore;
class KiviApi;
class QLocalSocket;
class QProcess;

namespace Kivi {
class ClipboardHistory;
class PlaybackController;
class RetainedAudioStore;
}

// The background service: owns the account session, microphone take, history,
// and the local control socket used by the window, CLI, and Omarchy hotkeys.
class KiviDaemon : public QObject {
    Q_OBJECT

public:
    explicit KiviDaemon(QObject *parent = nullptr);
    ~KiviDaemon() override;

    bool listen();
    QString socketPath() const;
    void prewarmCues();
    QJsonObject stateJson() const;
    using DictationSessionFactory = std::function<DictationSession *(const DictationConfig &, QObject *)>;
    void setDictationSessionFactory(DictationSessionFactory factory);
    void setApiBaseUrlForTests(const QUrl &url);

private:
    void onNewConnection();
    void onReadyRead(QLocalSocket *socket);
    void onDisconnected(QLocalSocket *socket);
    void handleRequest(QLocalSocket *socket, const QJsonObject &request);
    void reply(QLocalSocket *socket, const QJsonValue &id, bool ok, const QJsonObject &result = {},
               const QString &error = {});
    void sendEvent(QLocalSocket *socket, const QJsonObject &event);
    void broadcastEvent(const QJsonObject &event);
    void broadcastState();
    void broadcastHistory();
    QJsonArray historyItems(int limit = 100, const QString &query = {}) const;
    QJsonObject shortcutsEvent() const;
    void broadcastShortcuts();
    void clearShortcuts();
    QJsonObject usagePayload() const;
    QJsonObject usageEvent() const;
    void broadcastUsage();
    void clearUsage();
    void loadUsage(QLocalSocket *replySocket = nullptr, QJsonValue replyId = QJsonValue(),
                   bool retry = false);
    QJsonObject clipboardPayload() const;
    QJsonObject clipboardEvent() const;
    void broadcastClipboard();
    void syncClipboard();
    void startClipboardWatcher();
    void stopClipboardWatcher();
    void suppressClipboardText(const QString &text);
    bool clipboardSuppressed(const QString &text) const;
    void pruneClipboardSuppressed() const;
    void recordKiviClipboard(const QString &text);
    void loadShortcuts(QLocalSocket *replySocket = nullptr, QJsonValue replyId = QJsonValue());
    void applyShortcutsPage(const QJsonObject &page);
    QJsonObject memoryEvent() const;
    void broadcastMemory();
    void clearMemory();
    void loadMemory(QLocalSocket *replySocket = nullptr, QJsonValue replyId = QJsonValue());
    void applyMemoryForest(const QJsonObject &forest);
    void runMemoryMutation(const QByteArray &method, const QString &path, const QJsonObject &body,
                           QLocalSocket *socket, const QJsonValue &id);
    QJsonObject privacyEvent() const;
    void broadcastPrivacy();
    void clearPrivacy();
    void loadPrivacy(QLocalSocket *replySocket = nullptr, QJsonValue replyId = QJsonValue());
    void applyPrivacyRemote(const QJsonObject &remote, bool orgRoleKnown, bool orgCanEdit, const QString &orgName);
    void applyAccountScope();
    void reconcileRetainedAudio();
    bool purgeCompletedDeletion(const DeletionPurge &purge);
    bool retryOwedPurges();
    void dropDeletedTakeState(const DeletionPurge &purge);
    quint64 beginPrivacyMutation();
    void savePrivacyRetention(bool enabled, QLocalSocket *socket, const QJsonValue &id);
    void changePrivacyDeletion(bool schedule, QLocalSocket *socket, const QJsonValue &id);
    void savePrivacyOrgPolicy(bool changeZdr, bool enforceZdr, bool changePrivacyMode, bool privacyMode,
                              QLocalSocket *socket, const QJsonValue &id);
    QJsonObject stylesEvent() const;
    void broadcastStyles();
    void clearStyles();
    void loadStyles(QLocalSocket *replySocket = nullptr, QJsonValue replyId = QJsonValue(),
                    bool preserveError = false);
    quint64 beginStylesMutation();
    void saveStyleRomanize(bool enabled, QLocalSocket *socket, const QJsonValue &id);
    void saveStylePersonaCard(const QString &slug, const QString &card, QLocalSocket *socket,
                              const QJsonValue &id);
    void saveStyleAppAssignment(const QString &bundleId, const QString &targetPersonaSlug,
                                const QString &expectedPersonaSlug, QLocalSocket *socket,
                                const QJsonValue &id);
    void saveStyleAppTone(const QString &bundleId, const QString &personaSlug, const QString &card,
                          QLocalSocket *socket, const QJsonValue &id);
    void saveStyleAppReset(const QString &bundleId, QLocalSocket *socket, const QJsonValue &id);
    void saveStyleAppUndoReset(const QString &bundleId, QLocalSocket *socket, const QJsonValue &id);
    void saveStyleAppApplyToStyle(const QString &bundleId, QLocalSocket *socket, const QJsonValue &id);
    void saveStyleRules(const QJsonArray &rules, int baseRevision, bool includeRevision,
                        const QString &scope, const QString &personaSlug, const QString &bundleId,
                        const QJsonValue &excludedRuleIds, QLocalSocket *socket, const QJsonValue &id);
    QJsonObject settingsJson() const;
    bool startDictation();
    void startEdit();
    void beginSession(const QString &bearer);
    void stopDictation();
    void cancelDictation();
    void handleFinal(const QString &formatted, const QString &raw, const QString &persona, const QString &preset,
                     bool outputSuspect, bool formattingDegraded);
    void handleEditInstruction(const QString &instruction);
    void handleFailure(const QString &code, const QString &message);
    void finishSession(DictationSession *session);
    void syncPlayback();
    bool beginRetryForTake(const QString &takeId, QString *error);
    void startNextRetry();
    void startReplayRetry(const QString &takeId, const QByteArray &pcm, const QJsonObject &meta);
    void retryRawText(const QString &takeId, const QString &rawText, const QJsonObject &meta);
    void abandonRetry();
    void completeRetryHistory(const TakeRecord &record);

    Settings m_settings;
    AuthClient *m_auth = nullptr;
    HistoryStore *m_history = nullptr;
    Kivi::ClipboardHistory *m_clipboard = nullptr;
    Kivi::RetainedAudioStore *m_retainedAudio = nullptr;
    DeletionLedger *m_deletion = nullptr;
    Kivi::PlaybackController *m_playback = nullptr;
    QProcess *m_clipboardWatcher = nullptr;
    QString m_clipboardError;
    mutable QHash<QString, qint64> m_clipboardSuppressed;
    qint64 m_clipboardQuietUntil = 0;
    KiviApi *m_api = nullptr;
    CuePlayer *m_cues = nullptr;
    std::unique_ptr<QLockFile> m_ownerLock;
    QLocalServer *m_server = nullptr;
    QList<QLocalSocket *> m_clients;
    QHash<QLocalSocket *, QByteArray> m_buffers;
    DictationSession *m_session = nullptr;
    QString m_phase = QStringLiteral("idle");
    QString m_partial;
    QString m_lastText;
    QString m_lastRaw;
    QDateTime m_lastTextAt;
    QString m_error;
    QString m_outputWarning;
    QString m_lastTakeStatus;
    bool m_lastTakeRetryable = false;
    QString m_pendingEmail;
    QString m_currentTakeId;
    QString m_currentAppName;
    QString m_currentAppClass;
    bool m_otpSent = false;
    bool m_busy = false;
    bool m_oauthPending = false;
    bool m_starting = false;
    bool m_targetIsSelf = false;
    ActiveWindow m_currentTarget;
    bool m_editMode = false;
    bool m_editPending = false;
    quint64 m_editGeneration = 0;
    QString m_editBaseText;
    QString m_editAppName;
    QString m_editAppClass;
    qint64 m_editPid = 0;
    QJsonArray m_shortcuts;
    int m_shortcutActiveCount = 0;
    int m_shortcutActiveLimit = 0;
    bool m_shortcutsLoaded = false;
    bool m_shortcutsLoading = false;
    QString m_shortcutsError;
    Kivi::PlanUsage m_usage;
    bool m_usageLoaded = false;
    bool m_usageLoading = false;
    QString m_usageError;
    quint64 m_usageGeneration = 0;
    QJsonObject m_memoryForest;
    bool m_memoryLoaded = false;
    bool m_memoryLoading = false;
    QString m_memoryError;
    QJsonObject m_privacyState;
    bool m_privacyLoaded = false;
    bool m_privacyLoading = false;
    QString m_privacyError;
    QString m_privacyLocalWarning;
    QJsonObject m_stylesSnapshot;
    bool m_stylesLoaded = false;
    bool m_stylesLoading = false;
    QString m_stylesError;
    QString m_stylesUndoResetBundleId;
    bool m_stylesUndoResetAvailable = false;
    quint64 m_memoryGeneration = 0;
    quint64 m_shortcutsGeneration = 0;
    quint64 m_privacyGeneration = 0;
    quint64 m_stylesGeneration = 0;
    QString m_retryCurrentId;
    QStringList m_retryQueue;
    QJsonObject m_retryMeta;
    QByteArray m_retryPcm;
    bool m_retryAll = false;
    bool m_retryApiActive = false;
    quint64 m_retryGeneration = 0;
    Kivi::VoiceSendSettings m_voiceSendSettings;
    QString m_voiceSendTrigger;
    bool m_voiceSendEligible = false;
    bool m_voiceSendPending = false;
    DictationSessionFactory m_sessionFactory;
};
