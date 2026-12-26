#include "take/heykivi/kept_conversation.h"

namespace kivi::take::heykivi {

void KeptConversation::take(const Applied &applied) {
    m_conversation = applied.conversation;
    m_closed = applied.sessionClosed;
    m_restored = false;
}

bool KeptConversation::restore() {
    const QString account = owner();
    if (account.isEmpty() || !m_conversation.isEmpty())
        return false;
    m_conversation = m_store.load(account);
    m_restored = !m_conversation.isEmpty();
    return true;
}

void KeptConversation::save() {
    const QString account = owner();
    if (m_incognito || account.isEmpty())
        return;
    m_store.save(m_closed ? Conversation() : m_conversation, account);
}

void KeptConversation::drop() {
    m_conversation = {};
    m_closed = false;
    m_restored = false;
}

void KeptConversation::clear() {
    drop();
    m_store.clear();
}

QString KeptConversation::owner() const {
    const auto scope = m_account.scope();
    return scope ? scope->userId + u'/' + scope->orgId + u'/' + scope->workspaceId : QString();
}

} // namespace kivi::take::heykivi
