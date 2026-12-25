#pragma once

#include "core/timings.h"
#include "ui/tray/copy_acks.h"
#include "ui/tray/tray_rows.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace kivi::ui {

// Everything the popover shows and does. The owner writes the typed inputs and
// acts on the signals; the model never reaches into a service or a store.
// Maps exist only for the rows and confirmations QML reads.
class TrayPopoverModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool signedIn READ signedIn WRITE setSignedIn NOTIFY changed)
    Q_PROPERTY(bool loading READ loading WRITE setLoading NOTIFY changed)
    Q_PROPERTY(bool loadError READ loadError WRITE setLoadError NOTIFY changed)
    Q_PROPERTY(QString talkKey READ talkKey WRITE setTalkKey NOTIFY changed)
    Q_PROPERTY(QString narrationText READ narrationText WRITE setNarrationText NOTIFY changed)
    // "warn", "listen", "dim", or empty for plain. The member is the enum.
    Q_PROPERTY(QString narrationTone READ narrationTone WRITE setNarrationTone NOTIFY changed)
    Q_PROPERTY(bool clipboardOn READ clipboardOn WRITE setClipboardOn NOTIFY changed)
    Q_PROPERTY(QString clipboardCaptureError READ clipboardCaptureError WRITE setClipboardCaptureError NOTIFY changed)
    Q_PROPERTY(QString clipboardPersistenceError READ clipboardPersistenceError WRITE setClipboardPersistenceError
                   NOTIFY changed)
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

    enum class NarrationTone { Plain, Warn, Listen, Dim };

    using Copy = std::function<bool(const QString &text)>;

    // Without `copy` the desktop clipboard is used.
    explicit TrayPopoverModel(Copy copy = {}, const Kivi::Timings &timings = Kivi::kTimings,
                              QObject *parent = nullptr);

    bool signedIn() const { return m_signedIn; }
    bool loading() const { return m_loading; }
    bool loadError() const { return m_loadError; }
    QString talkKey() const { return m_talkKey; }
    QString narrationText() const { return m_narrationText; }
    QString narrationTone() const;
    bool clipboardOn() const { return m_clipboardOn; }
    QString clipboardCaptureError() const { return m_captureError; }
    QString clipboardPersistenceError() const { return m_persistenceError; }
    QString searchQuery() const { return m_searchQuery; }
    QString activeQuery() const { return m_activeQuery; }

    void setSignedIn(bool signedIn);
    void setLoading(bool loading) { set(m_loading, loading); }
    void setLoadError(bool loadError) { set(m_loadError, loadError); }
    void setTalkKey(const QString &talkKey) { set(m_talkKey, talkKey); }
    void setNarrationText(const QString &text) { set(m_narrationText, text); }
    void setNarrationTone(const QString &tone);
    void setClipboardOn(bool on) { set(m_clipboardOn, on); }
    void setClipboardCaptureError(const QString &error) { set(m_captureError, error); }
    void setClipboardPersistenceError(const QString &error) { set(m_persistenceError, error); }
    void setTakes(const QList<Take> &takes) { set(m_takes, takes); }
    void setClipboardEntries(const QList<Clip> &entries) { set(m_clipboard, entries); }
    void setRecoveredTakes(const QList<Recovered> &recovered) { set(m_recovered, recovered); }
    void setFailedTakes(const QList<FailedTake> &failed) { set(m_failed, failed); }
    void setRecoveryProgress(const Recovery &progress) { set(m_progress, progress); }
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
    template <typename T> void set(T &member, const T &value) {
        if (member == value)
            return;
        member = value;
        rebuild();
    }

    void rebuild(const QString &reveal = {});
    void applySearch();
    QString rowText(const QString &key) const;
    bool isRetried(const QString &key) const;

    Copy m_copy;
    Kivi::Timings m_timings;
    CopyAcks m_acks;
    QTimer m_debounce;

    bool m_signedIn = false;
    bool m_loading = false;
    bool m_loadError = false;
    QString m_talkKey;
    QString m_narrationText;
    NarrationTone m_narrationTone = NarrationTone::Plain;
    bool m_clipboardOn = false;
    QString m_captureError;
    QString m_persistenceError;
    QList<Take> m_takes;
    QList<Clip> m_clipboard;
    QList<Recovered> m_recovered;
    QList<FailedTake> m_failed;
    Recovery m_progress;
    QString m_searchQuery;
    QString m_activeQuery;

    QVariantList m_recentRows;
    QVariantList m_failedRows;
    int m_failedShown;
    QStringList m_focusKeys;
    QString m_focusedKey;
};

} // namespace kivi::ui
