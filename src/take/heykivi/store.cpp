#include "take/heykivi/store.h"

#include <QJsonDocument>

namespace kivi::take::heykivi {

void ConversationStore::save(const Conversation &conversation, const QString &owner) {
    if (conversation.isEmpty()) {
        clear();
        return;
    }
    const QJsonObject stored{{"owner", owner}, {"conversation", conversation.toJson()}};
    if (m_file.state() == kivi::store::SealedFile::State::Unreadable)
        m_file.read();
    m_file.write(QJsonDocument(stored).toJson(QJsonDocument::Compact));
}

Conversation ConversationStore::load(const QString &owner) {
    const QJsonObject stored = QJsonDocument::fromJson(m_file.read().bytes).object();
    if (stored.value("owner").toString() != owner)
        return {};
    return Conversation::fromJson(stored.value("conversation").toObject());
}

void ConversationStore::clear() {
    m_file.remove();
}

} // namespace kivi::take::heykivi
