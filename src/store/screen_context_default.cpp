#include "store/screen_context_default.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

namespace kivi::store {

bool looksLikeExistingInstall(const QString &settingsFile, const QString &credentialsFile,
                              const QString &historyFile, bool hasStoredLogin) {
    return hasStoredLogin || QFileInfo::exists(settingsFile) || QFileInfo::exists(credentialsFile)
           || QFileInfo::exists(historyFile);
}

bool resolveScreenContext(const QJsonObject &settings, InstallKind kind) {
    if (settings.contains(QStringLiteral("screenContext")))
        return settings.value(QStringLiteral("screenContext")).toBool(false);
    return kind == InstallKind::NewInstall;
}

bool resolveScreenContextForFiles(const QString &settingsFile, const QString &credentialsFile,
                                  const QString &historyFile, bool hasStoredLogin, InstallKind *kind) {
    const InstallKind resolved =
        looksLikeExistingInstall(settingsFile, credentialsFile, historyFile, hasStoredLogin)
            ? InstallKind::ExistingUser
            : InstallKind::NewInstall;
    if (kind)
        *kind = resolved;
    QJsonObject settings;
    QFile input(settingsFile);
    if (input.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
        if (document.isObject())
            settings = document.object();
    }
    return resolveScreenContext(settings, resolved);
}

} // namespace kivi::store
