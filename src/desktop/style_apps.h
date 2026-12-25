#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Kivi {

// An app the Styles picker can offer, found from its .desktop entry.
struct StyleInstalledApp {
    QString id;      // lowercased StartupWMClass, else desktop file id: the app key sent
    QString name;
    QString icon;    // Icon= value: a theme name or a path
    QString program; // lowercased file name Exec= runs, empty behind flatpak or snap
};

// One key per app across the ids the server may hold for it (Windows
// StylesAppIdentity folds, without the .exe).
QString styleAppKey(const QString &id);
bool styleAppIsKivi(const QString &id);
// Windows SXAppName.Fallback: the name shown for an app nothing else names.
QString styleAppFallbackName(const QString &id);

// The XDG application directories, plus the Flatpak and Snap exports.
QStringList styleApplicationDirs();
// Launchable apps sorted by name, one per key. Earlier directories win.
QList<StyleInstalledApp> styleInstalledApps(const QStringList &applicationDirs);

// The app for a file picked with "Choose another app…": a .desktop entry or an
// executable. Empty when it is neither, or is Kivi.
std::optional<StyleInstalledApp> styleChosenApp(const QString &path,
                                                const QList<StyleInstalledApp> &installed);

// The installed apps that own one of these window classes.
QList<StyleInstalledApp> styleRunningApps(const QList<StyleInstalledApp> &installed,
                                          const QStringList &windowClasses);

} // namespace Kivi
