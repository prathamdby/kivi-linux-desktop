#pragma once

#include "core/ports.h"
#include "take/heykivi/conversation.h"
#include "take/heykivi/store.h"

#include <QByteArray>
#include <QString>

namespace kivi::take::heykivi {

// The conversation in hand and its copy on disk, which belongs to one account.
class KeptConversation {
public:
    KeptConversation(AccountPort &account, const QString &path, const QByteArray &key)
        : m_account(account), m_store(path, key) {}

    Conversation &value() { return m_conversation; }
    const Conversation &value() const { return m_conversation; }
    bool isClosed() const { return m_closed; }
    bool isRestored() const { return m_restored; }
    const Turn *openQuestion() const { return m_closed ? nullptr : m_conversation.pendingTurn(); }

    void setIncognito(bool on) { m_incognito = on; }
    void take(const Applied &applied);
    bool restore(); // false when there is nothing to read back into
    void save() const;
    void clear();

private:
    QString owner() const;

    AccountPort &m_account;
    ConversationStore m_store;
    Conversation m_conversation;
    bool m_closed = false;
    bool m_restored = false;
    bool m_incognito = false;
};

} // namespace kivi::take::heykivi
