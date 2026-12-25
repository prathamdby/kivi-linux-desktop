#include "desktop/autostart.h"

#include "core/paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace Kivi::Autostart {

namespace {

QString quoteExecArg(const QString &path)
{
    bool simple = !path.isEmpty();
    for (const QChar c : path) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('/') && c != QLatin1Char('.') &&
            c != QLatin1Char('_') && c != QLatin1Char('-') && c != QLatin1Char('+')) {
            simple = false;
            break;
        }
    }
    if (simple)
        return path;
    QString escaped;
    for (const QChar c : path) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('"') || c == QLatin1Char('$') ||
            c == QLatin1Char('`'))
            escaped.append(QLatin1Char('\\'));
        escaped.append(c);
    }
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool writeAtomic(const QString &filePath, const QByteArray &data)
{
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath()))
        return false;
    QSaveFile file(filePath);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QHash<QString, QString> parseDesktopEntry(const QString &text)
{
    QHash<QString, QString> values;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('[')))
            continue;
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        values.insert(line.left(equals).trimmed(), line.mid(equals + 1).trimmed());
    }
    return values;
}

bool isDisabledEntry(const QHash<QString, QString> &values)
{
    const auto is = [&](const char *key, const char *value) {
        return values.value(QString::fromLatin1(key)).compare(QLatin1String(value), Qt::CaseInsensitive) == 0;
    };
    if (is("Hidden", "true") || is("X-GNOME-Autostart-enabled", "false"))
        return true;
    const QStringList desktops =
        qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts);
    const auto lists = [&](const char *key) {
        const QStringList named =
            values.value(QString::fromLatin1(key)).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        return std::any_of(desktops.begin(), desktops.end(),
                           [&](const QString &desktop) { return named.contains(desktop, Qt::CaseInsensitive); });
    };
    if (lists("NotShowIn"))
        return true;
    return !values.value(QStringLiteral("OnlyShowIn")).isEmpty() && !lists("OnlyShowIn");
}

} // namespace

Paths defaultPaths()
{
    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (configHome.isEmpty())
        configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (configHome.isEmpty())
        configHome = QDir::homePath() + QStringLiteral("/.config");
    return {configHome, KiviPaths::configDir()};
}

QString autostartDirectory(const Paths &paths)
{
    return paths.configHome + QStringLiteral("/autostart");
}

QString autostartFile(const Paths &paths)
{
    return autostartDirectory(paths) + QLatin1Char('/') + QLatin1String(kDesktopFileName);
}

QString choiceFile(const Paths &paths)
{
    return paths.kiviConfigDir + QLatin1Char('/') + QLatin1String(kChoiceFileName);
}

QString execLine(const QString &executablePath)
{
    return quoteExecArg(executablePath) + QLatin1Char(' ') + QLatin1String(kLaunchArgument);
}

QString desktopEntry(const QString &executablePath)
{
    return QStringLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=Kivi\n"
                          "Exec=%1\n"
                          "X-GNOME-Autostart-enabled=true\n")
        .arg(execLine(executablePath));
}

ReadResult readRegistered(const Paths &paths)
{
    const QString file = autostartFile(paths);
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return {false, {}};
    if (info.isDir())
        return {std::nullopt, QString::fromLatin1(kReadError)};
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return {std::nullopt, QString::fromLatin1(kReadError)};
    const QString text = QString::fromUtf8(input.readAll());
    const QHash<QString, QString> values = parseDesktopEntry(text);
    return {!isDisabledEntry(values), {}};
}

Choice recordedChoice(const Paths &paths)
{
    const QString file = choiceFile(paths);
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return Choice::None;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return Choice::Unreadable;
    const QString text = QString::fromUtf8(input.readAll()).trimmed();
    if (text == QLatin1String("1"))
        return Choice::On;
    if (text == QLatin1String("0"))
        return Choice::Off;
    return Choice::Unreadable;
}

bool recordChoice(const Paths &paths, bool enabled)
{
    return writeAtomic(choiceFile(paths), enabled ? QByteArrayLiteral("1\n") : QByteArrayLiteral("0\n"));
}

bool forgetChoice(const Paths &paths)
{
    const QString file = choiceFile(paths);
    if (!QFileInfo::exists(file))
        return true;
    return QFile::remove(file);
}

QString setRegistered(const Paths &paths, bool enabled, const QString &executablePath)
{
    const QString failure = QString::fromLatin1(kChangeError);
    if (!recordChoice(paths, enabled))
        return failure;
    if (enabled) {
        if (executablePath.trimmed().isEmpty())
            return failure;
        if (!writeAtomic(autostartFile(paths), desktopEntry(executablePath).toUtf8()))
            return failure;
    } else {
        const QString file = autostartFile(paths);
        if (QFileInfo::exists(file) && !QFile::remove(file))
            return failure;
    }
    const ReadResult verify = readRegistered(paths);
    if (!verify.registered.has_value() || *verify.registered != enabled)
        return failure;
    return {};
}

bool registerOnceByDefault(const Paths &paths, const QString &executablePath, bool existingUser, QString *log)
{
    const Choice choice = recordedChoice(paths);
    if (choice != Choice::None) {
        if (choice == Choice::Unreadable && log)
            *log = QStringLiteral("could not read the recorded open-at-restart choice");
        return true;
    }
    // An entry someone already turned off stays off.
    const bool turnedOff = QFileInfo::exists(autostartFile(paths))
        && readRegistered(paths).registered == std::optional<bool>(false);
    if (existingUser || turnedOff) {
        const ReadResult current = readRegistered(paths);
        if (!current.registered.has_value()) {
            if (log)
                *log = current.error;
            return true;
        }
        if (!recordChoice(paths, *current.registered)) {
            if (log)
                *log = QStringLiteral("could not record the existing open-at-sign-in state");
            return false;
        }
        return true;
    }
    const QString error = setRegistered(paths, true, executablePath);
    if (error.isEmpty())
        return true;
    const bool forgot = forgetChoice(paths);
    if (log) {
        *log = forgot ? QStringLiteral("registration failed (%1); will offer again next launch").arg(error)
                      : QStringLiteral("registration failed (%1) and its record could not be undone; startup stays off until changed in Settings")
                            .arg(error);
    }
    return false;
}

bool isLaunchedAtLogin(const QStringList &args)
{
    for (const QString &arg : args) {
        if (arg.trimmed().compare(QLatin1String(kLaunchArgument), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

} // namespace Kivi::Autostart
