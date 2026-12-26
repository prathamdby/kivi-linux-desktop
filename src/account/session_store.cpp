#include "account/session_store.h"

#include "core/paths.h"
#include "store/securestore.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QSaveFile>

namespace kivi::account {

namespace {

std::optional<Credentials> signInIn(const QByteArray &raw) {
    const Credentials read = Credentials::fromJson(QJsonDocument::fromJson(raw).object());
    if (read.sessionToken.isEmpty())
        return std::nullopt;
    return read;
}

} // namespace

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

SavedSignIn SessionStore::load() {
    const bool keyring = usesKeyring();
    const Kivi::SecureStore::Secret stored =
        keyring ? Kivi::SecureStore::keyringRead(keyringKey())
                : Kivi::SecureStore::Secret{Kivi::SecureStore::SecretState::Absent, {}};
    m_mayBeInKeyring = stored.state != Kivi::SecureStore::SecretState::Absent;

    QFile file(m_file);
    const QByteArray raw = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    std::optional<Credentials> read = signInIn(raw);
    if (read && keyring) {
        m_keyring.store(keyringKey(), QString::fromUtf8(raw), [this](bool moved) {
            if (moved) {
                m_mayBeInKeyring = true;
                QFile::remove(m_file);
            }
        });
    } else if (!read) {
        read = signInIn(stored.value.toUtf8());
    }
    if (read)
        m_sessionToken = read->sessionToken;
    return {read, !read && keyring && stored.state == Kivi::SecureStore::SecretState::Failed};
}

void SessionStore::save(const Credentials &credentials, QObject *context, std::function<void(bool)> kept) {
    const QString before = std::exchange(m_sessionToken, credentials.sessionToken);
    write(credentials.toJson(), [this, token = credentials.sessionToken, before,
                                 waiting = QPointer<QObject>(context), kept = std::move(kept)](bool ok) {
        if (!ok && m_sessionToken == token)
            m_sessionToken = before;
        if (kept && waiting)
            kept(ok);
    });
}

void SessionStore::update(const Credentials &credentials) {
    if (credentials.sessionToken == m_sessionToken)
        write(credentials.toJson(), [](bool) {});
}

void SessionStore::write(const QByteArray &payload, std::function<void(bool)> done) {
    if (!usesKeyring()) {
        done(writeFile(payload));
        return;
    }
    m_keyring.store(keyringKey(), QString::fromUtf8(payload), [this, payload, done = std::move(done)](bool stored) {
        if (!stored) {
            done(writeFile(payload));
            return;
        }
        m_mayBeInKeyring = true;
        // A file left behind would be taken for the newer sign-in.
        done(!QFile::exists(m_file) || QFile::remove(m_file) || writeFile(payload));
    });
}

bool SessionStore::writeFile(const QByteArray &payload) const {
    KiviPaths::ensureDir(QFileInfo(m_file).absolutePath());
    QSaveFile file(m_file);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(payload);
    return file.commit();
}

void SessionStore::clear(QObject *context, std::function<void(bool)> removed) {
    m_sessionToken.clear();
    QFile::remove(m_file);
    const auto report = [this, waiting = QPointer<QObject>(context), removed = std::move(removed)](bool keyringGone) {
        // An older change may have fallen back to the file since it was removed.
        QFile::remove(m_file);
        if (removed && waiting)
            removed(keyringGone && !QFile::exists(m_file));
    };
    if (!usesKeyring()) {
        report(true);
        return;
    }
    m_keyring.remove(keyringKey(), m_mayBeInKeyring, [this, report](bool gone) {
        m_mayBeInKeyring = m_mayBeInKeyring && !gone;
        report(gone);
    });
}

} // namespace kivi::account
