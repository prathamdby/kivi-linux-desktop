#pragma once

#include <QByteArray>
#include <QString>

namespace Kivi::SecureStore {

// Secret Service via `secret-tool` (service "kivi", attribute "key").
bool keyringAvailable();
QString keyringLookup(const QString &key);
bool keyringStore(const QString &key, const QString &value);
bool keyringClear(const QString &key);

// Returns a stable 32-byte per-installation key for `name`. Prefers Secret
// Service and falls back to a 0600 key file under the app data directory.
QByteArray dataKey(const QString &name);

// Authenticated encryption (HMAC-SHA256 CTR keystream + HMAC-SHA256 tag).
QByteArray encrypt(const QByteArray &plaintext, const QByteArray &key);
bool decrypt(const QByteArray &ciphertext, const QByteArray &key, QByteArray *plaintext);

bool isEncrypted(const QByteArray &bytes);

} // namespace Kivi::SecureStore
