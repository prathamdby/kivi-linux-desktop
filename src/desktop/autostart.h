#pragma once

#include <QString>
#include <QStringList>
#include <optional>

// XDG autostart for "Open at restart" (I3). Desktop-neutral: a standard
// $XDG_CONFIG_HOME/autostart/kivi.desktop entry plus a choice marker so new
// installs are enabled once while existing users keep their current state.
namespace Kivi::Autostart {

struct Paths {
    QString configHome;    // $XDG_CONFIG_HOME, e.g. ~/.config
    QString kiviConfigDir; // Kivi's own config directory (~/.config/kivi)
};

inline constexpr const char *kDesktopFileName = "kivi.desktop";
inline constexpr const char *kChoiceFileName = "autostart-choice";
inline constexpr const char *kLaunchArgument = "--launched-at-login";
inline constexpr const char *kReadError = "Couldn't read startup settings.";
inline constexpr const char *kChangeError =
    "Couldn't change open at restart. Try again or check your startup apps.";

enum class Choice { None, On, Off, Unreadable };

struct ReadResult {
    std::optional<bool> registered;
    QString error;
};

Paths defaultPaths();
QString autostartFile(const Paths &paths);
QString choiceFile(const Paths &paths);
QString autostartDirectory(const Paths &paths);
QString execLine(const QString &executablePath);
QString desktopEntry(const QString &executablePath);

ReadResult readRegistered(const Paths &paths);
Choice recordedChoice(const Paths &paths);
bool recordChoice(const Paths &paths, bool enabled);
bool forgetChoice(const Paths &paths);

// Returns an empty string on success, or the user-visible error.
QString setRegistered(const Paths &paths, bool enabled, const QString &executablePath);

// First-run default: no recorded choice -> existing users keep what they have
// and record it; new users get the entry enabled once. Logs failures in *log.
bool registerOnceByDefault(const Paths &paths, const QString &executablePath, bool existingUser,
                           QString *log = nullptr);

bool isLaunchedAtLogin(const QStringList &args);

} // namespace Kivi::Autostart
