#include "store/sealed_file.h"

#include "core/paths.h"
#include "store/securestore.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace kivi::store {

namespace {

namespace SecureStore = Kivi::SecureStore;

QString keyFilePath(const QString &name) {
    return KiviPaths::dataDir() + QStringLiteral("/keys/") + name + QStringLiteral(".key");
}

QString keyringName(const QString &name) {
    return QStringLiteral("data-key-") + name;
}

struct FileKey {
    // False when the file is there and cannot be opened.
    bool readable = true;
    // Empty when there is no file or it holds no key.
    QByteArray key;
};

FileKey readFileKey(const QString &name) {
    QFile file(keyFilePath(name));
    if (!file.exists())
        return {};
    if (!file.open(QIODevice::ReadOnly))
        return {false, {}};
    const QByteArray raw = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return {false, {}};
    const QByteArray stored = raw.trimmed();
    for (const QByteArray &key : {raw, stored, QByteArray::fromBase64(stored, QByteArray::Base64UrlEncoding),
                                  QByteArray::fromBase64(stored)}) {
        if (key.size() == SecureStore::kKeyBytes)
            return {true, key};
    }
    return {};
}

bool writeOwnerOnly(const QString &path, const QByteArray &bytes) {
    KiviPaths::ensureDir(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return file.write(bytes) == bytes.size() && file.commit();
}

} // namespace

SealedFile::SealedFile(QString path, QString keyName, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_path(std::move(path)), m_keyName(std::move(keyName)) {
    m_recheck.setInterval(timings.store.keyringRecheck);
    connect(&m_recheck, &QTimer::timeout, this, [this] {
        SecureStore::keyringIsOpen(this, [this](bool open) {
            if (!open || !m_keyringFailed)
                return;
            m_keyringFailed = false;
            m_recheck.stop();
            emit keyringOpened();
        });
    });
}

SealedFile::Content SealedFile::read() {
    m_state = State::Unreadable;
    QFile file(m_path);
    if (!file.exists()) {
        m_state = State::Read;
        return {};
    }
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return {};
    if (!SecureStore::isEncrypted(raw)) {
        m_state = State::Read;
        return {raw, false};
    }
    QByteArray plain;
    if (!m_key.isEmpty() && SecureStore::decrypt(raw, m_key, &plain)) {
        m_state = State::Read;
        return {plain};
    }
    const Keys had = keys();
    for (const QByteArray &key : had.found) {
        if (SecureStore::decrypt(raw, key, &plain)) {
            m_key = key;
            m_state = State::Read;
            return {plain};
        }
    }
    if (had.keyringAnswered && had.fileReadable) {
        m_key.clear();
        m_state = State::Lost;
    }
    return {};
}

bool SealedFile::write(const QByteArray &plain) {
    if (m_state == State::Unreadable)
        return false;
    const QByteArray key = m_key.isEmpty() ? writingKey() : m_key;
    if (key.isEmpty() || !writeOwnerOnly(m_path, SecureStore::encrypt(plain, key)))
        return false;
    m_key = key;
    m_state = State::Read;
    return true;
}

bool SealedFile::remove() {
    if (QFile::exists(m_path) && !QFile::remove(m_path))
        return false;
    m_state = State::Read;
    return true;
}

SealedFile::Keys SealedFile::keys() {
    SecureStore::Secret secret;
    if (SecureStore::keyringAvailable() && !m_keyringFailed) {
        secret = SecureStore::keyringRead(keyringName(m_keyName));
        if (secret.state == SecureStore::SecretState::Failed)
            keyringFailed();
    }
    const FileKey file = readFileKey(m_keyName);
    Keys keys;
    const QByteArray decoded = QByteArray::fromBase64(secret.value.toUtf8(), QByteArray::Base64UrlEncoding);
    if (decoded.size() == SecureStore::kKeyBytes)
        keys.found << decoded;
    if (!file.key.isEmpty())
        keys.found << file.key;
    keys.keyringAnswered = secret.state != SecureStore::SecretState::Failed;
    keys.fileReadable = file.readable;
    return keys;
}

// A key is made only when there is certainly none: in the keyring if it takes
// it, in the file otherwise. Where there is no keyring at all, the file says.
QByteArray SealedFile::writingKey() {
    const Keys had = keys();
    if (!had.found.isEmpty())
        return had.found.first();
    if (!had.fileReadable || (!had.keyringAnswered && SecureStore::keyringAvailable()))
        return {};
    const QByteArray key = SecureStore::newKey();
    if (SecureStore::keyringStore(keyringName(m_keyName),
                                  QString::fromLatin1(key.toBase64(QByteArray::Base64UrlEncoding))))
        return key;
    // The same key, so it does not matter if the keyring took it after all.
    return writeOwnerOnly(keyFilePath(m_keyName), key) ? key : QByteArray();
}

void SealedFile::keyringFailed() {
    m_keyringFailed = true;
    if (!m_recheck.isActive())
        m_recheck.start();
}

} // namespace kivi::store
