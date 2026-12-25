#pragma once

#include "take/heykivi/conversation.h"

#include <QByteArray>

namespace kivi::take::heykivi {

class ConversationStore {
public:
    ConversationStore(const QString &path, const QByteArray &key) : m_path(path), m_key(key) {}

    void save(const Conversation &conversation, const QString &owner) const;
    Conversation load(const QString &owner) const;
    void clear() const;

private:
    QString m_path;
    QByteArray m_key;
};

} // namespace kivi::take::heykivi
