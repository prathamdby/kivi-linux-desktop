#pragma once

#include "account/credentials.h"
#include "store/securestore.h"

#include <QString>

#include <functional>
#include <optional>

namespace kivi::account {

// What load() found.
struct SavedSignIn {
    std::optional<Credentials> credentials;
    // None was found, and the keyring could not be asked whether it holds one.
    bool askLater = false;
};

// Where the sign-in lives: the Secret Service for the person's own session file,
// otherwise that file, readable by its owner only. A file that is there is newer
// than what the keyring holds. Changes reach the keyring without holding up the
// caller, in the order asked.
class SessionStore {
public:
    explicit SessionStore(QString file);

    // Waits for the keyring. Moves a sign-in found in the file into it.
    SavedSignIn load();
    // The name the sign-in has in the keyring.
    QString keyringKey() const;
    // A change is still on its way to the keyring.
    bool writing() const { return m_keyring.busy(); }
    // Keeps a new sign-in. `kept` is not called once `context` is gone.
    void save(const Credentials &credentials, QObject *context = nullptr, std::function<void(bool)> kept = {});
    // Keeps a new token, unless another sign-in or a sign-out has been asked for since.
    void update(const Credentials &credentials);
    // Removes the sign-in. `removed` hears whether neither the keyring nor the
    // file certainly holds it any more, unless `context` is gone.
    void clear(QObject *context = nullptr, std::function<void(bool)> removed = {});

private:
    bool usesKeyring() const;
    void write(const QByteArray &payload, std::function<void(bool)> done);
    bool writeFile(const QByteArray &payload) const;

    QString m_file;
    // Of the sign-in last asked to be kept.
    QString m_sessionToken;
    // The keyring holds a sign-in, or could not say.
    bool m_mayBeInKeyring = false;
    // Last, so that it finishes while the rest is still here.
    Kivi::SecureStore::KeyringWrites m_keyring;
};

} // namespace kivi::account
