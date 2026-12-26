#include "desktop/portal/restore_token.h"

#include "core/paths.h"

#include <QFile>
#include <QSaveFile>

namespace kivi::desktop::portal {

namespace {

constexpr qint64 kMaxBytes = 1024;

QString path() {
    return KiviPaths::dataDir() + QStringLiteral("/remote-desktop-token");
}

} // namespace

QString savedRestoreToken() {
    QFile file(path());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.read(kMaxBytes)).trimmed();
}

bool saveRestoreToken(const QString &token) {
    if (token.isEmpty()) {
        QFile::remove(path());
        return false;
    }
    KiviPaths::ensureDir(KiviPaths::dataDir());
    QSaveFile file(path());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.write(token.toUtf8());
    return file.commit();
}

} // namespace kivi::desktop::portal
