#pragma once

#include <QJsonObject>
#include <QString>

namespace kivi::store {

enum class InstallKind { NewInstall, ExistingUser };

// True when the machine already has Kivi state: a settings file, a saved login, or history.
bool looksLikeExistingInstall(const QString &settingsFile, const QString &credentialsFile, const QString &historyFile,
                              bool hasStoredLogin = false);

// An existing install keeps the stored value, and stays off when the key is absent.
// A new install is on unless a stored value is present.
bool resolveScreenContext(const QJsonObject &settings, InstallKind kind);

bool resolveScreenContextForFiles(const QString &settingsFile, const QString &credentialsFile,
                                  const QString &historyFile, bool hasStoredLogin = false,
                                  InstallKind *kind = nullptr);

} // namespace kivi::store
