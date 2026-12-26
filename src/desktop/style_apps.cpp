#include "desktop/style_apps.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

namespace {

constexpr int kMaxFiles = 2000;
constexpr qint64 kMaxDesktopBytes = 1048576;

QString programOf(const QString &exec) {
    const QStringList tokens = QProcess::splitCommand(exec);
    for (const QString &token : tokens) {
        const QString name = QFileInfo(token).fileName().toLower();
        if (name == u"env"_s || token.contains(u'='))
            continue;
        return name == u"flatpak"_s || name == u"snap"_s ? QString() : name;
    }
    return {};
}

std::optional<StyleInstalledApp> readEntry(const QString &path, const QString &desktopId) {
    QFile file(path);
    const qint64 length = file.size();
    if (length <= 0 || length > kMaxDesktopBytes || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    QHash<QString, QString> values;
    bool inEntry = false;
    const QStringList lines = QString::fromUtf8(file.readAll()).split(u'\n');
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[')) {
            inEntry = line == u"[Desktop Entry]"_s;
            continue;
        }
        const int equals = line.indexOf(u'=');
        if (inEntry && equals > 0 && !line.startsWith(u'#'))
            values.insert(line.left(equals).trimmed(), line.mid(equals + 1).trimmed());
    }
    const auto flag = [&values](const char *key) {
        return values.value(QLatin1String(key)) == u"true"_s;
    };
    const QString name = values.value(u"Name"_s);
    const QString exec = values.value(u"Exec"_s);
    if (values.value(u"Type"_s) != u"Application"_s || flag("NoDisplay") || flag("Hidden")
        || name.isEmpty() || exec.contains(u"--app-id="_s)
        || name.contains(u"uninstall"_s, Qt::CaseInsensitive))
        return std::nullopt;
    const QString wmClass = values.value(u"StartupWMClass"_s);
    StyleInstalledApp app;
    app.id = (wmClass.isEmpty() ? desktopId : wmClass).toLower();
    app.name = name;
    app.icon = values.value(u"Icon"_s);
    app.program = programOf(exec);
    if (styleAppIsKivi(app.id) || styleAppIsKivi(desktopId))
        return std::nullopt;
    return app;
}

} // namespace

QString styleAppKey(const QString &id) {
    static const QHash<QString, QString> folds{
        {u"whatsapp.root"_s, u"whatsapp"_s},
        {u"com.whatsapp"_s, u"whatsapp"_s},
        {u"com.anthropic.claude"_s, u"claude"_s},
        {u"claude-desktop"_s, u"claude"_s},
        {u"com.openai.chatgpt"_s, u"chatgpt"_s},
        {u"com.slack"_s, u"slack"_s},
        {u"com.discord"_s, u"discord"_s},
        {u"org.telegram.messenger"_s, u"telegram"_s},
        {u"com.microsoft.office.outlook"_s, u"outlook"_s},
    };
    QString key = id.trimmed().toLower();
    if (key.endsWith(u".desktop"_s))
        key.chop(8);
    if (key.endsWith(u".exe"_s))
        key.chop(4);
    return folds.value(key, key);
}

bool styleAppIsKivi(const QString &id) {
    const QString lower = id.trimmed().toLower();
    return lower.startsWith(u"ai.sarvam.kivi"_s) || lower.startsWith(u"com.sarvam.kivi"_s)
        || lower == u"kivi"_s || lower == u"kivi.exe"_s || lower == u"kivi.app.exe"_s;
}

QStringList styleApplicationDirs() {
    QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    dirs << QDir::homePath() + u"/.local/share/flatpak/exports/share/applications"_s
         << u"/var/lib/flatpak/exports/share/applications"_s
         << u"/var/lib/snapd/desktop/applications"_s;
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
        QDirIterator it(dir, {u"*.desktop"_s}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && files < kMaxFiles) {
            paths.append(it.next());
            ++files;
        }
        paths.sort();
        for (const QString &path : std::as_const(paths)) {
            QString desktopId = QDir(dir).relativeFilePath(path);
            desktopId.chop(8);
            desktopId.replace(u'/', u'-');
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
    if (info.suffix() == u"desktop"_s)
        return readEntry(path, info.completeBaseName());
    const QString program = info.fileName().toLower();
    if (!info.isExecutable() || styleAppIsKivi(program))
        return std::nullopt;
    for (const StyleInstalledApp &app : installed) {
        if (app.program == program)
            return app;
    }
    return StyleInstalledApp{program, {}, {}, program};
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

} // namespace kivi::desktop
