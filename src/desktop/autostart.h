#pragma once

#include "core/types.h"

#include <QString>
#include <QStringList>

#include <optional>

namespace kivi::desktop {

struct AutostartPaths {
    QString configHome;
    QString kiviConfigDir;
};

enum class AutostartChoice { None, On, Off, Unreadable };

struct AutostartRead {
    std::optional<bool> registered;
    Message error;
};

AutostartPaths autostartDefaultPaths();
QString autostartFile(const AutostartPaths &paths);
QString autostartChoiceFile(const AutostartPaths &paths);
QString autostartDirectory(const AutostartPaths &paths);
QString autostartExecLine(const QString &executablePath);
QString autostartDesktopEntry(const QString &executablePath);

AutostartRead autostartRead(const AutostartPaths &paths);
AutostartChoice autostartRecordedChoice(const AutostartPaths &paths);
bool autostartRecordChoice(const AutostartPaths &paths, bool enabled);
bool autostartForgetChoice(const AutostartPaths &paths);

// Empty on success. Otherwise the sentence the person sees.
Message autostartSet(const AutostartPaths &paths, bool enabled, const QString &executablePath);

// No recorded choice: an existing user keeps what they have and records it; a new user is enabled once.
bool autostartRegisterOnce(const AutostartPaths &paths, const QString &executablePath, bool existingUser,
                           Message *error = nullptr);

bool autostartLaunchedAtLogin(const QStringList &args);

} // namespace kivi::desktop
