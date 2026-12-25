#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Kivi::Tray {

struct PopoverTimings {
    int searchDebounceMs = 150;
    int copyAckMs = 1500;
    int copyFadeMs = 150;
};

// Everything the popover shows and does. The owner writes the input properties
// (tray_rows.h documents the map keys) and acts on the signals; the model never
// reaches into a service or a store.
class TrayPopoverModel : public QObject {
    Q_OBJECT
    // Inputs.
    Q_PROPERTY(bool signedIn READ signedIn WRITE setSignedIn NOTIFY changed)
    Q_PROPERTY(bool loading READ loading WRITE setLoading NOTIFY changed)
    Q_PROPERTY(bool loadError READ loadError WRITE setLoadError NOTIFY changed)
    Q_PROPERTY(QString talkKey READ talkKey WRITE setTalkKey NOTIFY changed)
    // What the running take says, empty between takes; the tone is "warn",
    // "listen", "dim" or anything else for plain.
    Q_PROPERTY(QString narrationText READ narrationText WRITE setNarrationText NOTIFY changed)
    Q_PROPERTY(QString narrationTone READ narrationTone WRITE setNarrationTone NOTIFY changed)
    Q_PROPERTY(bool clipboardOn READ clipboardOn WRITE setClipboardOn NOTIFY changed)
    Q_PROPERTY(QString clipboardCaptureError READ clipboardCaptureError WRITE setClipboardCaptureError NOTIFY changed)
    Q_PROPERTY(QString clipboardPersistenceError READ clipboardPersistenceError WRITE setClipboardPersistenceError
                   NOTIFY changed)
    Q_PROPERTY(QVariantList takes READ takes WRITE setTakes NOTIFY changed)
    Q_PROPERTY(QVariantList clipboardEntries READ clipboardEntries WRITE setClipboardEntries NOTIFY changed)
    Q_PROPERTY(QVariantList recoveredTakes READ recoveredTakes WRITE setRecoveredTakes NOTIFY changed)
    Q_PROPERTY(QVariantList failedTakes READ failedTakes WRITE setFailedTakes NOTIFY changed)
    Q_PROPERTY(QVariantMap recoveryProgress READ recoveryProgress WRITE setRecoveryProgress NOTIFY changed)
    // What was typed, and what is searched for once typing pauses.
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(QString activeQuery READ activeQuery NOTIFY changed)
    // Outputs.
    Q_PROPERTY(QString clipboardLabel READ clipboardLabel NOTIFY changed)
    Q_PROPERTY(QString clipboardTooltip READ clipboardTooltip NOTIFY changed)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY changed)
    Q_PROPERTY(bool refreshFailed READ refreshFailed NOTIFY changed)
    Q_PROPERTY(QVariantList recentRows READ recentRows NOTIFY recentRowsChanged)
    Q_PROPERTY(bool failedVisible READ failedVisible NOTIFY changed)
    Q_PROPERTY(QString failedTitle READ failedTitle NOTIFY changed)
    Q_PROPERTY(QVariantList failedRows READ failedRows NOTIFY failedRowsChanged)
    Q_PROPERTY(bool retryBusy READ retryBusy NOTIFY changed)
    Q_PROPERTY(bool retryAllVisible READ retryAllVisible NOTIFY changed)
    Q_PROPERTY(QString retryAllTooltip READ retryAllTooltip NOTIFY changed)
    Q_PROPERTY(QString retryAllName READ retryAllName NOTIFY changed)
    Q_PROPERTY(QString recoveryStatus READ recoveryStatus NOTIFY changed)
    Q_PROPERTY(bool recoveryDone READ recoveryDone NOTIFY changed)
    Q_PROPERTY(bool showMoreVisible READ showMoreVisible NOTIFY changed)
    // Row key to {text, error, fading}: the answer to a click on that row.
    Q_PROPERTY(QVariantMap copyAcks READ copyAcks NOTIFY copyAcksChanged)

public:
    static constexpr int SearchMaxLength = 512;

    using Copy = std::function<bool(const QString &text)>;

    // Without `copy` the desktop clipboard is used.
    explicit TrayPopoverModel(Copy copy = {}, PopoverTimings timings = {}, QObject *parent = nullptr);

    bool signedIn() const { return m_signedIn; }
    bool loading() const { return m_loading; }
    bool loadError() const { return m_loadError; }
    QString talkKey() const { return m_talkKey; }
    QString narrationText() const { return m_narrationText; }
    QString narrationTone() const { return m_narrationTone; }
    bool clipboardOn() const { return m_clipboardOn; }
    QString clipboardCaptureError() const { return m_captureError; }
    QString clipboardPersistenceError() const { return m_persistenceError; }
    QVariantList takes() const { return m_takes; }
    QVariantList clipboardEntries() const { return m_clipboardEntries; }
    QVariantList recoveredTakes() const { return m_recovered; }
    QVariantList failedTakes() const { return m_failed; }
    QVariantMap recoveryProgress() const { return m_progress; }
    QString searchQuery() const { return m_searchQuery; }
    QString activeQuery() const { return m_activeQuery; }

    void setSignedIn(bool signedIn);
    void setLoading(bool loading) { set(m_loading, loading); }
    void setLoadError(bool loadError) { set(m_loadError, loadError); }
    void setTalkKey(const QString &talkKey) { set(m_talkKey, talkKey); }
    void setNarrationText(const QString &text) { set(m_narrationText, text); }
    void setNarrationTone(const QString &tone) { set(m_narrationTone, tone); }
    void setClipboardOn(bool on) { set(m_clipboardOn, on); }
    void setClipboardCaptureError(const QString &error) { set(m_captureError, error); }
    void setClipboardPersistenceError(const QString &error) { set(m_persistenceError, error); }
    void setTakes(const QVariantList &takes) { set(m_takes, takes); }
    void setClipboardEntries(const QVariantList &entries) { set(m_clipboardEntries, entries); }
    void setRecoveredTakes(const QVariantList &recovered) { set(m_recovered, recovered); }
    void setFailedTakes(const QVariantList &failed) { set(m_failed, failed); }
    void setRecoveryProgress(const QVariantMap &progress) { set(m_progress, progress); }
    void setSearchQuery(const QString &query);

    QString clipboardLabel() const;
    QString clipboardTooltip() const;
    QString emptyText() const;
    bool refreshFailed() const { return m_signedIn && m_loadError; }
    QVariantList recentRows() const { return m_recentRows; }
    bool failedVisible() const;
    QString failedTitle() const;
    QVariantList failedRows() const { return m_failedRows; }
    bool retryBusy() const;
    bool retryAllVisible() const;
    QString retryAllTooltip() const;
    QString retryAllName() const;
    QString recoveryStatus() const;
    bool recoveryDone() const;
    bool showMoreVisible() const;
    QVariantMap copyAcks() const;

    Q_INVOKABLE void copyRow(const QString &key);
    Q_INVOKABLE void showMoreFailed();
    Q_INVOKABLE void toggleClipboard();
    Q_INVOKABLE void retry(const QString &key);
    Q_INVOKABLE void retryAll();
    Q_INVOKABLE void dismissFailed(const QString &key);
    Q_INVOKABLE void refresh() { emit refreshRequested(); }
    Q_INVOKABLE void open();
    Q_INVOKABLE void openHistory();
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void quit();
    Q_INVOKABLE void dismiss() { emit dismissRequested(); }
    // The view reports which row control has focus, or "" for none.
    Q_INVOKABLE void setFocusedKey(const QString &key) { m_focusedKey = key; }
    // The popover went away; the next opening starts from the short lists.
    Q_INVOKABLE void reset();

signals:
    void changed();
    void searchQueryChanged();
    void recentRowsChanged();
    void failedRowsChanged();
    void copyAcksChanged();
    // The rows were rebuilt under the focused control: focus `key` again, or
    // the search box when the key is "search".
    void focusRequested(const QString &key);

    void dismissRequested();
    void openRequested();
    void historyRequested(const QString &query);
    void settingsRequested();
    void quitRequested();
    void clipboardToggleRequested(bool on);
    void refreshRequested();
    void retryRequested(const QString &key);
    void retryAllRequested();
    void dismissFailedRequested(const QString &key);

private:
    struct Ack {
        QString text;
        bool error = false;
        bool fading = false;
        int revision = 0;
    };

    template <typename T> void set(T &member, const T &value) {
        if (member == value)
            return;
        member = value;
        rebuild();
    }

    void rebuild(const QString &reveal = {});
    void applySearch();
    void expireAck(const QString &key, int revision);
    void removeAck(const QString &key, int revision);
    QString rowText(const QString &key) const;
    bool isRetried(const QString &key) const;

    Copy m_copy;
    PopoverTimings m_timings;
    QTimer m_debounce;

    bool m_signedIn = false;
    bool m_loading = false;
    bool m_loadError = false;
    QString m_talkKey;
    QString m_narrationText;
    QString m_narrationTone;
    bool m_clipboardOn = false;
    QString m_captureError;
    QString m_persistenceError;
    QVariantList m_takes;
    QVariantList m_clipboardEntries;
    QVariantList m_recovered;
    QVariantList m_failed;
    QVariantMap m_progress;
    QString m_searchQuery;
    QString m_activeQuery;

    QVariantList m_recentRows;
    QVariantList m_failedRows;
    int m_failedShown;
    QHash<QString, Ack> m_acks;
    int m_ackRevision = 0;
    QStringList m_focusKeys;
    QString m_focusedKey;
};

} // namespace Kivi::Tray
