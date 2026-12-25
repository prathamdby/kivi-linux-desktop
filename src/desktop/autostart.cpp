#include "desktop/autostart.h"

#include "core/paths.h"
#include "desktop/targets.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

namespace {

constexpr const char *kChoiceFileName = "autostart-choice";
constexpr const char *kLaunchArgument = "--launched-at-login";

Message notice(const char *text) {
    return {text, {}, {}};
}

Message readError() {
    return notice(QT_TRANSLATE_NOOP("Kivi", "Couldn't read startup settings."));
}

Message changeError() {
    return notice(QT_TRANSLATE_NOOP("Kivi", "Couldn't change open at restart. Try again or check your startup apps."));
}

Message stuckError() {
    return notice(QT_TRANSLATE_NOOP(
        "Kivi", "Couldn't turn on open at restart. It stays off until you change it in Settings."));
}

QString quoteExecArg(const QString &path) {
    bool simple = !path.isEmpty();
    for (const QChar character : path) {
        if (!character.isLetterOrNumber() && character != u'/' && character != u'.' && character != u'_'
            && character != u'-' && character != u'+') {
            simple = false;
            break;
        }
    }
    if (simple)
        return path;
    QString escaped;
    for (const QChar character : path) {
        if (character == u'\\' || character == u'"' || character == u'$' || character == u'`')
            escaped.append(u'\\');
        else if (character == u'%')
            escaped.append(u'%');
        escaped.append(character);
    }
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool writeAtomic(const QString &filePath, const QByteArray &data) {
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath()))
        return false;
    QSaveFile file(filePath);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QHash<QString, QString> parseDesktopEntry(const QString &text) {
    QHash<QString, QString> values;
    for (const QString &raw : text.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(u'#') || line.startsWith(u'['))
            continue;
        const qsizetype equals = line.indexOf(u'=');
        if (equals <= 0)
            continue;
        values.insert(line.left(equals).trimmed(), line.mid(equals + 1).trimmed());
    }
    return values;
}

bool listsDesktop(const QHash<QString, QString> &values, const char *key, const QStringList &desktops) {
    const QStringList named = values.value(QString::fromLatin1(key)).split(u';', Qt::SkipEmptyParts);
    return std::any_of(desktops.begin(), desktops.end(), [&](const QString &desktop) {
        return named.contains(desktop, Qt::CaseInsensitive);
    });
}

bool isDisabledEntry(const QHash<QString, QString> &values) {
    const auto is = [&](const char *key, const char *value) {
        return values.value(QLatin1String(key)).compare(QLatin1String(value), Qt::CaseInsensitive) == 0;
    };
    if (is("Hidden", "true") || is("X-GNOME-Autostart-enabled", "false"))
        return true;
    const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':', Qt::SkipEmptyParts);
    if (listsDesktop(values, "NotShowIn", desktops))
        return true;
    return !values.value(QStringLiteral("OnlyShowIn")).isEmpty() && !listsDesktop(values, "OnlyShowIn", desktops);
}

} // namespace

AutostartPaths autostartDefaultPaths() {
    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (configHome.isEmpty())
        configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (configHome.isEmpty())
        configHome = QDir::homePath() + QStringLiteral("/.config");
    return {configHome, KiviPaths::configDir()};
}

QString autostartDirectory(const AutostartPaths &paths) {
    return paths.configHome + QStringLiteral("/autostart");
}

QString autostartFile(const AutostartPaths &paths) {
    return autostartDirectory(paths) + u'/' + QLatin1String(kAppId) + u".desktop"_s;
}

QString autostartChoiceFile(const AutostartPaths &paths) {
    return paths.kiviConfigDir + u'/' + QLatin1String(kChoiceFileName);
}

QString autostartExecLine(const QString &executablePath) {
    return quoteExecArg(executablePath) + u' ' + QLatin1String(kLaunchArgument);
}

QString autostartDesktopEntry(const QString &executablePath) {
    return QStringLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=Kivi\n"
                          "Exec=%1\n"
                          "X-GNOME-Autostart-enabled=true\n")
        .arg(autostartExecLine(executablePath));
}

AutostartRead autostartRead(const AutostartPaths &paths) {
    const QString file = autostartFile(paths);
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return {false, {}};
    if (info.isDir())
        return {std::nullopt, readError()};
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return {std::nullopt, readError()};
    return {!isDisabledEntry(parseDesktopEntry(QString::fromUtf8(input.readAll()))), {}};
}

AutostartChoice autostartRecordedChoice(const AutostartPaths &paths) {
    const QString file = autostartChoiceFile(paths);
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return AutostartChoice::None;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return AutostartChoice::Unreadable;
    const QString text = QString::fromUtf8(input.readAll()).trimmed();
    if (text == u"1"_s)
        return AutostartChoice::On;
    if (text == u"0"_s)
        return AutostartChoice::Off;
    return AutostartChoice::Unreadable;
}

bool autostartRecordChoice(const AutostartPaths &paths, bool enabled) {
    return writeAtomic(autostartChoiceFile(paths), enabled ? QByteArrayLiteral("1\n") : QByteArrayLiteral("0\n"));
}

bool autostartForgetChoice(const AutostartPaths &paths) {
    const QString file = autostartChoiceFile(paths);
    if (!QFileInfo::exists(file))
        return true;
    return QFile::remove(file);
}

Message autostartSet(const AutostartPaths &paths, bool enabled, const QString &executablePath) {
    if (!autostartRecordChoice(paths, enabled))
        return changeError();
    if (enabled) {
        if (executablePath.trimmed().isEmpty()
            || !writeAtomic(autostartFile(paths), autostartDesktopEntry(executablePath).toUtf8()))
            return changeError();
    } else if (QFileInfo::exists(autostartFile(paths)) && !QFile::remove(autostartFile(paths))) {
        return changeError();
    }
    const AutostartRead verify = autostartRead(paths);
    if (!verify.registered.has_value() || *verify.registered != enabled)
        return changeError();
    return {};
}

bool autostartRegisterOnce(const AutostartPaths &paths, const QString &executablePath, bool existingUser,
                           Message *error) {
    const AutostartChoice choice = autostartRecordedChoice(paths);
    if (choice != AutostartChoice::None) {
        if (choice == AutostartChoice::Unreadable && error)
            *error = readError();
        return true;
    }
    const bool turnedOff =
        QFileInfo::exists(autostartFile(paths)) && autostartRead(paths).registered == std::optional<bool>(false);
    if (existingUser || turnedOff) {
        const AutostartRead current = autostartRead(paths);
        if (!current.registered.has_value()) {
            if (error)
                *error = current.error;
            return true;
        }
        if (!autostartRecordChoice(paths, *current.registered)) {
            if (error)
                *error = changeError();
            return false;
        }
        return true;
    }
    const Message failure = autostartSet(paths, true, executablePath);
    if (failure.isEmpty())
        return true;
    if (error)
        *error = autostartForgetChoice(paths) ? failure : stuckError();
    return false;
}

bool autostartLaunchedAtLogin(const QStringList &args) {
    for (const QString &arg : args) {
        if (arg.trimmed().compare(QLatin1String(kLaunchArgument), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

} // namespace kivi::desktop
