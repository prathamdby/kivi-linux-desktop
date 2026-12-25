#pragma once

#include "audio/cues.h"
#include "core/ports.h"
#include "take/retry_sources.h"
#include "take/session.h"
#include "take/take.h"

#include <QObject>
#include <QQueue>

#include <functional>
#include <memory>
#include <optional>

class HistoryStore;
class SettingsStore;

namespace Kivi {
class ClipboardHistory;
class RetainedAudioStore;
}

namespace kivi::take {

struct Services {
    const SettingsStore &settings;
    HistoryStore &history;
    Kivi::RetainedAudioStore &recordings;
    Kivi::ClipboardHistory &clipboard;
    AccountPort &account;
    DesktopPort &desktop;
    Notices &notices;
    const Kivi::Timings &timings;
    SessionFactory makeSession;
    std::function<void(CuePlayer::Cue)> playCue;
    std::function<void(bool dictating)> setDictating; // lowers other audio
};

// Runs one take at a time and answers every command in every stage of it
// (commands.h). Retries wait in line for the slot; the paste runs after the slot
// is free.
class Controller : public QObject, public TakePort {
    Q_OBJECT

public:
    explicit Controller(Services services, QObject *parent = nullptr);
    ~Controller() override;

    void command(TakeCommand command, const QString &takeId, Reply reply) override;
    TakeSnapshot snapshot() const override;
    QSet<QString> retryableTakes() const override;

    void takeDeleted(const QString &takeId) override;
    void historyCleared() override;
    void accountDataDeleted(const DeletionPurge &purge) override;
    void recordingsDiscarded() override;
    void scopeChanged() override;
    void signedOut() override;

signals:
    void changed();
    void level(double value);
    void historyChanged();

private:
    struct LastResult {
        QString takeId;
        QString text;
        QString raw;
        QDateTime at;
        AccountScope scope;
        QString status;
        QString warning;
        bool retryable = false;
    };
    struct PendingCommand {
        TakeCommand command;
        QString takeId;
        Reply reply;
    };

    void run(const PendingCommand &pending);
    void refuse(const Reply &reply, const Message &why);
    void readSelection(const Reply &reply);
    void onSelection(const std::optional<FocusedWindow> &window, const Selection &selection);
    void queueRetry(const QString &takeId, const Reply &reply);
    void queueAllRetries(const Reply &reply);

    void addRetries(const QStringList &takes);
    void startNextRetry();
    void stopRunningRetry(const QString &reason);
    void stopRetries(const QString &reason);
    bool retrying() const;

    Spec newSpec(Kind kind) const;
    void beginNew(Spec spec, const QString &reason); // replaces a retry, for the given reason
    void begin(Spec spec);
    void onStageChanged();
    void onFinished(const Outcome &outcome);
    void leaveSlot(const QString &reason);

    void deliver(const Delivery &delivery, const Outcome &outcome, const Spec &spec);
    void clearNotices();
    QString phase() const;
    void publish();

    Services m_services;
    RetrySources m_retrySources;
    std::unique_ptr<Take> m_take; // the slot
    QStringList m_retryQueue;
    LastResult m_last;
    QString m_phase;

    struct EditRequest {
        Reply reply;
        std::unique_ptr<QObject> waiting = std::make_unique<QObject>();
    };
    std::optional<EditRequest> m_preparing; // the selection is being read
    QQueue<PendingCommand> m_waiting;       // what was asked for meanwhile
};

} // namespace kivi::take
