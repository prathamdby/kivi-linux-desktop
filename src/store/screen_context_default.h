#pragma once

#include <QJsonObject>
#include <QString>

// "Read nearby text" defaults: on for new installs, stored value kept for
// existing users, and an existing settings file that lacks the key stays off.
namespace Kivi::ScreenContextDefault {

enum class InstallKind { NewInstall, ExistingUser };

// True when the machine already has Kivi state from before this update:
// a settings file, a saved login, or history. A login kept in the Secret
// Service leaves no file, so the caller passes it as hasStoredLogin.
bool looksLikeExistingInstall(const QString &settingsFile, const QString &credentialsFile,
                              const QString &historyFile, bool hasStoredLogin = false);

// Existing install: `screenContext` from the file, false when the key is absent.
// New install: true unless a stored value is present (which is kept).
bool resolveScreenContext(const QJsonObject &settings, InstallKind kind);

// Reads the settings JSON without touching any other store.
// Call before this launch creates any of these files, then save the result.
bool resolveForFiles(const QString &settingsFile, const QString &credentialsFile, const QString &historyFile,
                     bool hasStoredLogin = false, InstallKind *kind = nullptr);

} // namespace Kivi::ScreenContextDefault
