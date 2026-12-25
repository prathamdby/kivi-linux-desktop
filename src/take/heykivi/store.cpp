#include "take/heykivi/store.h"

#include "store/securestore.h"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace kivi::take::heykivi {

void ConversationStore::save(const Conversation &conversation, const QString &owner) const {
    if (conversation.isEmpty()) {
        clear();
        return;
    }
    const QJsonObject stored{{"owner", owner}, {"conversation", conversation.toJson()}};
    const QByteArray sealed =
        Kivi::SecureStore::encrypt(QJsonDocument(stored).toJson(QJsonDocument::Compact), m_key);
    QSaveFile file(m_path);
    if (sealed.isEmpty() || !file.open(QIODevice::WriteOnly))
        return;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(sealed);
    file.commit();
}

Conversation ConversationStore::load(const QString &owner) const {
    QFile file(m_path);
    QByteArray plain;
    if (!file.open(QIODevice::ReadOnly) || !Kivi::SecureStore::decrypt(file.readAll(), m_key, &plain))
        return {};
    const QJsonObject stored = QJsonDocument::fromJson(plain).object();
    if (stored.value("owner").toString() != owner)
        return {};
    return Conversation::fromJson(stored.value("conversation").toObject());
}

void ConversationStore::clear() const {
    QFile::remove(m_path);
}

} // namespace kivi::take::heykivi
