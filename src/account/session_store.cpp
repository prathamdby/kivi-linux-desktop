#include "account/session_store.h"

#include "core/paths.h"
#include "store/securestore.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace kivi::account {

SessionStore::SessionStore(QString file)
    : m_file(file.isEmpty() ? KiviPaths::credentialsFile() : std::move(file)) {}

// A session file anywhere else stays self-contained and never reaches the
// person's keyring.
bool SessionStore::usesKeyring() const {
    return m_file == KiviPaths::credentialsFile() && Kivi::SecureStore::keyringAvailable();
}

QString SessionStore::keyringKey() const {
    const QByteArray hash = QCryptographicHash::hash(QFileInfo(m_file).absoluteFilePath().toUtf8(),
                                                     QCryptographicHash::Sha256);
    return QStringLiteral("auth-") + QString::fromLatin1(hash.toHex().left(20));
}

std::optional<Credentials> SessionStore::load() const {
    const bool keyring = usesKeyring();
    QByteArray raw = keyring ? Kivi::SecureStore::keyringLookup(keyringKey()).toUtf8() : QByteArray();
    const bool fromFile = raw.isEmpty();
    if (fromFile) {
        QFile file(m_file);
        if (!file.open(QIODevice::ReadOnly))
            return std::nullopt;
        raw = file.readAll();
    }
    const Credentials read = Credentials::fromJson(QJsonDocument::fromJson(raw).object());
    if (read.sessionToken.isEmpty())
        return std::nullopt;
    if (fromFile && keyring && Kivi::SecureStore::keyringStore(keyringKey(), QString::fromUtf8(raw)))
        QFile::remove(m_file);
    return read;
}

bool SessionStore::save(const Credentials &credentials) const {
    const QByteArray payload = credentials.toJson();
    if (usesKeyring() && Kivi::SecureStore::keyringStore(keyringKey(), QString::fromUtf8(payload))) {
        QFile::remove(m_file);
        return true;
    }
    KiviPaths::ensureDir(QFileInfo(m_file).absolutePath());
    QSaveFile file(m_file);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(payload);
    if (!file.commit())
        return false;
    QFile::setPermissions(m_file, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

void SessionStore::clear() const {
    if (usesKeyring())
        Kivi::SecureStore::keyringClear(keyringKey());
    QFile::remove(m_file);
}

bool SessionStore::isEmpty() const {
    if (usesKeyring())
        return Kivi::SecureStore::keyringLookup(keyringKey()).isEmpty();
    return !QFileInfo::exists(m_file);
}

} // namespace kivi::account
