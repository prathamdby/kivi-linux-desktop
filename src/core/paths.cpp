#include "core/paths.h"

#include <QDir>
#include <QStandardPaths>

#include <unistd.h>

namespace {

QString envOr(const char *name, const QString &fallback) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value;
}

} // namespace

namespace KiviPaths {

QString configDir() {
    return envOr("KIVI_CONFIG_DIR", QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
}

QString dataDir() {
    return envOr("KIVI_DATA_DIR", QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
}

QString runtimeDir() {
    const QString fallback = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString base = fallback.isEmpty() ? QString("/tmp/kivi-%1").arg(static_cast<qulonglong>(::getuid()))
                                            : fallback;
    return envOr("KIVI_RUNTIME_DIR", base + "/kivi");
}

QString socketPath() {
    return envOr("KIVI_SOCKET_PATH", runtimeDir() + "/control.sock");
}

QString settingsFile() {
    return configDir() + "/settings.json";
}

QString credentialsFile() {
    return dataDir() + "/session.json";
}

QString historyFile() {
    return dataDir() + "/history.sqlite";
}

QString textRingFile() {
    return dataDir() + "/text-ring.json";
}

void ensureDir(const QString &path) {
    if (!path.isEmpty())
        QDir().mkpath(path);
}

} // namespace KiviPaths
