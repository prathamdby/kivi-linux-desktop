#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

class QProcess;
class QTimer;

namespace Kivi::SecureStore {

// Secret Service via `secret-tool` (service "kivi", attribute "key"). These
// functions wait for it, so they are for startup; later changes go through
// KeyringWrites.
bool keyringAvailable();

enum class SecretState {
    Found,
    // The keyring certainly holds nothing under the name.
    Absent,
    // It could not be asked or would not say: locked, too slow or broken.
    Failed
};

struct Secret {
    SecretState state = SecretState::Failed;
    // Empty unless found.
    QString value;
};

Secret keyringRead(const QString &key);
// The value of keyringRead().
QString keyringLookup(const QString &key);
bool keyringStore(const QString &key, const QString &value);
bool keyringClear(const QString &key);

// Changes to the keyring, made one at a time in the order asked, without holding
// up the caller. What is still waiting when this is destroyed is finished then,
// however long the keyring takes.
class KeyringWrites : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(bool ok)>;

    explicit KeyringWrites(QObject *parent = nullptr);
    ~KeyringWrites() override;

    void store(const QString &key, const QString &value, Done done);
    // `ok`: the keyring certainly holds nothing under `key` any more. `held`: it
    // is known to have held something, so not finding it is no proof.
    void remove(const QString &key, bool held, Done done);

private:
    enum class Step { Store, Clear, Lookup, Search };
    struct Change {
        Step step;
        QString key;
        QByteArray value;
        bool held;
        Done done;
    };

    void add(Change change);
    void start();
    void stepEnded();

    QList<Change> m_changes;
    // Of the first change, while it is being made.
    QProcess *m_process = nullptr;
    QTimer *m_limit = nullptr;
};

// The 32-byte keys this installation has for `name`, from the keyring and from a
// 0600 key file under the app data directory, the one to write with first. Empty
// when there is none or none can be read now.
QList<QByteArray> storedKeys(const QString &name);
// The key to write with. A key is made only when there is certainly none yet, in
// the keyring if it takes it and in the file otherwise. Empty: no key can be had
// now, and what is stored must be left as it is. Only for a caller with nothing
// stored that needs an older key.
QByteArray writingKey(const QString &name);

// Authenticated encryption (HMAC-SHA256 CTR keystream + HMAC-SHA256 tag).
QByteArray encrypt(const QByteArray &plaintext, const QByteArray &key);
bool decrypt(const QByteArray &ciphertext, const QByteArray &key, QByteArray *plaintext);

bool isEncrypted(const QByteArray &bytes);

} // namespace Kivi::SecureStore
