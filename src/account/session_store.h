#pragma once

#include "account/credentials.h"

#include <QString>
#include <optional>

namespace kivi::account {

// Where the sign-in lives: the Secret Service for the person's own session
// file, otherwise that file, readable by its owner only.
class SessionStore {
public:
    explicit SessionStore(QString file);

    // Moves a sign-in found in the file into the keyring when there is one.
    std::optional<Credentials> load() const;
    bool save(const Credentials &credentials) const;
    void clear() const;
    // Neither the keyring entry nor the file is left.
    bool isEmpty() const;

private:
    bool usesKeyring() const;
    QString keyringKey() const;

    QString m_file;
};

} // namespace kivi::account
