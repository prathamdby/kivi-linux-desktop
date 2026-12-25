#include "store/screen_context_default.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

namespace Kivi::ScreenContextDefault {

bool looksLikeExistingInstall(const QString &settingsFile, const QString &credentialsFile,
                              const QString &historyFile, bool hasStoredLogin)
{
    return hasStoredLogin || QFileInfo::exists(settingsFile) || QFileInfo::exists(credentialsFile)
        || QFileInfo::exists(historyFile);
}

bool resolveScreenContext(const QJsonObject &settings, InstallKind kind)
{
    if (settings.contains(QStringLiteral("screenContext")))
        return settings.value(QStringLiteral("screenContext")).toBool(false);
    return kind == InstallKind::NewInstall;
}

bool resolveForFiles(const QString &settingsFile, const QString &credentialsFile, const QString &historyFile,
                     bool hasStoredLogin, InstallKind *kind)
{
    const InstallKind resolvedKind =
        looksLikeExistingInstall(settingsFile, credentialsFile, historyFile, hasStoredLogin)
            ? InstallKind::ExistingUser
            : InstallKind::NewInstall;
    if (kind)
        *kind = resolvedKind;
    QJsonObject settings;
    QFile input(settingsFile);
    if (input.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
        if (document.isObject())
            settings = document.object();
    }
    return resolveScreenContext(settings, resolvedKind);
}

} // namespace Kivi::ScreenContextDefault
