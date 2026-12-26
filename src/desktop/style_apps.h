#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace kivi::desktop {

// An app the Styles picker can offer, found from its .desktop entry.
struct StyleInstalledApp {
    QString id;
    QString name;
    QString icon;
    QString program;
};

// One key per app across the ids the server may hold for it.
QString styleAppKey(const QString &id);
bool styleAppIsKivi(const QString &id);

// The XDG application directories, plus the Flatpak and Snap exports.
QStringList styleApplicationDirs();
QList<StyleInstalledApp> styleInstalledApps(const QStringList &applicationDirs);

// A .desktop entry or an executable picked with "Choose another app…". Empty when it is neither, or is Kivi.
// An executable that no installed app runs has no name of its own.
std::optional<StyleInstalledApp> styleChosenApp(const QString &path, const QList<StyleInstalledApp> &installed);

QList<StyleInstalledApp> styleRunningApps(const QList<StyleInstalledApp> &installed,
                                          const QStringList &windowClasses);

} // namespace kivi::desktop
