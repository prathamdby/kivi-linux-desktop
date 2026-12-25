#include "desktop/style_apps.h"

#include <QDir>
#include <QDirIterator>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

namespace Kivi {

namespace {

constexpr int kMaxFiles = 2000;
constexpr qint64 kMaxDesktopBytes = 1048576;

QString programOf(const QString &exec) {
    const QStringList tokens = QProcess::splitCommand(exec);
    for (const QString &token : tokens) {
        const QString name = QFileInfo(token).fileName().toLower();
        if (name == QLatin1String("env") || token.contains(QLatin1Char('=')))
            continue;
        return name == QLatin1String("flatpak") || name == QLatin1String("snap") ? QString() : name;
    }
    return QString();
}

std::optional<StyleInstalledApp> readEntry(const QString &path, const QString &desktopId) {
    QFile file(path);
    const qint64 length = file.size();
    if (length <= 0 || length > kMaxDesktopBytes || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    QHash<QString, QString> values;
    bool inEntry = false;
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inEntry = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        const int equals = line.indexOf(QLatin1Char('='));
        if (inEntry && equals > 0 && !line.startsWith(QLatin1Char('#')))
            values.insert(line.left(equals).trimmed(), line.mid(equals + 1).trimmed());
    }
    const auto set = [&values](const char *key) {
        return values.value(QLatin1String(key)) == QLatin1String("true");
    };
    const QString name = values.value(QStringLiteral("Name"));
    const QString exec = values.value(QStringLiteral("Exec"));
    // Windows also leaves out uninstallers and browser web apps (SXInstalledApps).
    if (values.value(QStringLiteral("Type")) != QLatin1String("Application") || set("NoDisplay")
        || set("Hidden") || name.isEmpty() || exec.contains(QLatin1String("--app-id="))
        || name.contains(QLatin1String("uninstall"), Qt::CaseInsensitive))
        return std::nullopt;
    const QString wmClass = values.value(QStringLiteral("StartupWMClass"));
    StyleInstalledApp app;
    app.id = (wmClass.isEmpty() ? desktopId : wmClass).toLower();
    app.name = name;
    app.icon = values.value(QStringLiteral("Icon"));
    app.program = programOf(exec);
    if (styleAppIsKivi(app.id) || styleAppIsKivi(desktopId))
        return std::nullopt;
    return app;
}

} // namespace

QString styleAppKey(const QString &id) {
    static const QHash<QString, QString> folds{
        {QStringLiteral("whatsapp.root"), QStringLiteral("whatsapp")},
        {QStringLiteral("com.whatsapp"), QStringLiteral("whatsapp")},
        {QStringLiteral("com.anthropic.claude"), QStringLiteral("claude")},
        {QStringLiteral("claude-desktop"), QStringLiteral("claude")},
        {QStringLiteral("com.openai.chatgpt"), QStringLiteral("chatgpt")},
        {QStringLiteral("com.slack"), QStringLiteral("slack")},
        {QStringLiteral("com.discord"), QStringLiteral("discord")},
        {QStringLiteral("org.telegram.messenger"), QStringLiteral("telegram")},
        {QStringLiteral("com.microsoft.office.outlook"), QStringLiteral("outlook")},
    };
    QString key = id.trimmed().toLower();
    if (key.endsWith(QLatin1String(".desktop")))
        key.chop(8);
    if (key.endsWith(QLatin1String(".exe")))
        key.chop(4);
    return folds.value(key, key);
}

bool styleAppIsKivi(const QString &id) {
    const QString lower = id.trimmed().toLower();
    return lower.startsWith(QLatin1String("ai.sarvam.kivi"))
        || lower.startsWith(QLatin1String("com.sarvam.kivi")) || lower == QLatin1String("kivi")
        || lower == QLatin1String("kivi.exe") || lower == QLatin1String("kivi.app.exe");
}

QString styleAppFallbackName(const QString &id) {
    QString name = id.trimmed();
    if (name.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
        name.chop(8);
    if (name.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive))
        name.chop(4);
    else if (name.contains(QLatin1Char('.')))
        name = name.mid(name.lastIndexOf(QLatin1Char('.')) + 1);
    if (name.isEmpty())
        return id;
    name[0] = name.at(0).toUpper();
    return name;
}

QStringList styleApplicationDirs() {
    QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    dirs << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications")
         << QStringLiteral("/var/lib/flatpak/exports/share/applications")
         << QStringLiteral("/var/lib/snapd/desktop/applications");
    dirs.removeDuplicates();
    return dirs;
}

QList<StyleInstalledApp> styleInstalledApps(const QStringList &applicationDirs) {
    QList<StyleInstalledApp> apps;
    QSet<QString> desktopIds;
    QHash<QString, qsizetype> keys;
    int files = 0;
    for (const QString &dir : applicationDirs) {
        QStringList paths;
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && files < kMaxFiles) {
            paths.append(it.next());
            ++files;
        }
        paths.sort();
        for (const QString &path : std::as_const(paths)) {
            QString desktopId = QDir(dir).relativeFilePath(path);
            desktopId.chop(8);
            desktopId.replace(QLatin1Char('/'), QLatin1Char('-'));
            // A hidden entry still masks the same id in a later directory.
            if (desktopIds.contains(desktopId))
                continue;
            desktopIds.insert(desktopId);
            const auto app = readEntry(path, desktopId);
            if (!app)
                continue;
            const QString key = styleAppKey(app->id);
            const auto found = keys.constFind(key);
            if (found == keys.constEnd()) {
                keys.insert(key, apps.size());
                apps.append(*app);
            } else if (app->name.size() < apps[*found].name.size()) {
                apps[*found] = *app;
            }
        }
    }
    std::sort(apps.begin(), apps.end(), [](const StyleInstalledApp &a, const StyleInstalledApp &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return apps;
}

std::optional<StyleInstalledApp> styleChosenApp(const QString &path,
                                                const QList<StyleInstalledApp> &installed) {
    const QFileInfo info(path);
    if (!info.isFile())
        return std::nullopt;
    if (info.suffix() == QLatin1String("desktop"))
        return readEntry(path, info.completeBaseName());
    const QString program = info.fileName().toLower();
    if (!info.isExecutable() || styleAppIsKivi(program))
        return std::nullopt;
    for (const StyleInstalledApp &app : installed) {
        if (app.program == program)
            return app;
    }
    return StyleInstalledApp{program, styleAppFallbackName(info.completeBaseName()), QString(),
                             program};
}

QList<StyleInstalledApp> styleRunningApps(const QList<StyleInstalledApp> &installed,
                                          const QStringList &windowClasses) {
    QSet<QString> running;
    for (const QString &windowClass : windowClasses)
        running.insert(styleAppKey(windowClass));
    QList<StyleInstalledApp> apps;
    for (const StyleInstalledApp &app : installed) {
        if (running.contains(styleAppKey(app.id)))
            apps.append(app);
    }
    return apps;
}

} // namespace Kivi
