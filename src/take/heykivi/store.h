#pragma once

#include "store/sealed_file.h"
#include "take/heykivi/conversation.h"

namespace kivi::take::heykivi {

// The one conversation kept on disk, sealed, and tagged with the account it belongs to.
class ConversationStore {
public:
    explicit ConversationStore(const QString &path) : m_file(path, QStringLiteral("hey-kivi")) {}

    void save(const Conversation &conversation, const QString &owner);
    Conversation load(const QString &owner);
    void clear();

private:
    kivi::store::SealedFile m_file;
};

} // namespace kivi::take::heykivi
