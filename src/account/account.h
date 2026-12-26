#pragma once

#include "account/auth_session.h"
#include "account/data.h"
#include "account/deletion_coordinator.h"
#include "account/kivi_api.h"

#include <memory>

class HistoryStore;
namespace Kivi {
class ClipboardHistory;
class RetainedAudioStore;
}
namespace kivi::store {
class TextRing;
}

namespace kivi::account {

// The account as the rest of the service sees it: who is signed in, tokens and
// requests for a take, what the account keeps on the server, and the removal of
// its data from this machine.
class Account : public AccountModule {
    Q_OBJECT

public:
    // The sign-in and the deletion ledger live where KiviPaths says.
    Account(const Kivi::Endpoints &endpoints, const Kivi::Timings &timings, HistoryStore &history,
            Kivi::RetainedAudioStore &recordings, Kivi::ClipboardHistory &clipboard, store::TextRing &textRing,
            Notices &notices, QObject *parent = nullptr);
    ~Account() override;

    void setTake(TakePort &take) override { m_take = &take; }
    void registerCommands(Commands &commands) override;
    // Needs the take. Finishes what was owed and reads what a saved sign-in shows.
    void start() override;
    SignInState signInState() const override { return m_auth.state(); }

    std::optional<AccountScope> scope() const override { return m_auth.scope(); }
    void bearer(QObject *context, BearerCallback callback) override;
    void refreshBearer(QObject *context, BearerCallback callback) override;
    void get(const QString &path, QObject *context, ApiCallback callback) override;
    void post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback callback) override;
    void usageChanged() override;

private:
    // What this machine keeps for the account, which a deletion empties.
    struct LocalData {
        HistoryStore &history;
        Kivi::RetainedAudioStore &recordings;
        Kivi::ClipboardHistory &clipboard;
        store::TextRing &textRing;
    };

    void registerSignIn(Commands &commands);
    // Sign-out with the removal of the account's local data.
    void signOut();
    // A sign-in attempt's end, told to the person through the shared notice.
    Reply signInEnded();
    void applyScope();
    // Builds the data of `scope`, replacing what was there.
    void enter(const std::optional<AccountScope> &scope);
    const Resource *resource(const QString &topic) const;
    void publish(const QString &topic);

    Kivi::Endpoints m_endpoints;
    Kivi::Timings m_timings;
    LocalData m_local;
    Notices &m_notices;
    AuthSession m_auth;
    KiviApi m_api;
    TakePort *m_take = nullptr;
    Commands *m_commands = nullptr;
    std::unique_ptr<DeletionLedger> m_ledger;
    std::unique_ptr<DeletionCoordinator> m_deletions;
    std::unique_ptr<Data> m_data;
    std::optional<AccountScope> m_scope;
};

} // namespace kivi::account
