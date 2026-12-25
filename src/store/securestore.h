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
// Calls `done` with whether `key` can be read and written without a prompt: the
// default collection is there and unlocked, and `key` is not held by locked ones
// alone. Asks without waiting and without prompting; `done` is not called once
// `context` is gone.
void keyringIsOpen(QObject *context, const QString &key, std::function<void(bool)> done);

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

inline constexpr int kKeyBytes = 32;
// A new random key of kKeyBytes.
QByteArray newKey();

// Authenticated encryption (HMAC-SHA256 CTR keystream + HMAC-SHA256 tag).
QByteArray encrypt(const QByteArray &plaintext, const QByteArray &key);
bool decrypt(const QByteArray &ciphertext, const QByteArray &key, QByteArray *plaintext);

bool isEncrypted(const QByteArray &bytes);

} // namespace Kivi::SecureStore
