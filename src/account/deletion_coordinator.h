#pragma once

#include "core/ports.h"
#include "store/deletion.h"

#include <optional>

class HistoryStore;
namespace Kivi {
class ClipboardHistory;
class RetainedAudioStore;
}
namespace kivi::store {
class TextRing;
}

namespace kivi::account {

// Removes from this machine what the account's owner deleted on the server, and
// what a sign-out leaves behind. An owed purge is remembered until every store
// has finished it.
class DeletionCoordinator : public QObject {
    Q_OBJECT

public:
    DeletionCoordinator(DeletionLedger &ledger, HistoryStore &history, Kivi::RetainedAudioStore &recordings,
                        Kivi::ClipboardHistory &clipboard, store::TextRing &textRing, TakePort &take);

    // The account signed in now, if any.
    void setScope(const std::optional<AccountScope> &scope) { m_scope = scope; }
    // Acts on the receipt of a completed deletion in the privacy state.
    void applyPrivacyReply(const AccountScope &scope, const QJsonObject &privacy);
    bool retryOwed();
    // Brings back the rows of failed recordings that history has lost.
    void reconcile();
    // Signs out of this machine: the account's clipboard history, paste text and
    // failed recordings go, and `signOut` drops the sign-in, telling what it is given
    // whether the stored copy is gone. What could not be removed then shows as
    // localWarning().
    void removeAccountData(const std::function<void(std::function<void(bool)>)> &signOut);
    const Message &localWarning() const { return m_warning; }
    void clearWarning() { setWarning({}); }

signals:
    void historyChanged();
    void warningChanged();
    // Everything the server kept for the signed-in account is gone.
    void accountWidePurged();

private:
    bool purge(const DeletionPurge &deletion);
    void setWarning(const Message &warning);

    DeletionLedger &m_ledger;
    HistoryStore &m_history;
    Kivi::RetainedAudioStore &m_recordings;
    Kivi::ClipboardHistory &m_clipboard;
    store::TextRing &m_textRing;
    TakePort &m_take;
    std::optional<AccountScope> m_scope;
    Message m_warning;
};

} // namespace kivi::account
