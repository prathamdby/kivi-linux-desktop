#include "desktop/styles_app_choice.h"

#include <QFile>
#include <QFileInfo>

namespace Kivi {
namespace {

bool endsWithCi(const QString &value, const QString &suffix) {
    return value.size() >= suffix.size() && value.right(suffix.size()).compare(suffix, Qt::CaseInsensitive) == 0;
}

bool isKiviKey(const QString &key) {
    const QString text = key.trimmed().toLower();
    if (text.isEmpty())
        return false;
    if (text.startsWith(QStringLiteral("ai.sarvam.kivi")) || text.startsWith(QStringLiteral("com.sarvam.kivi")))
        return true;
    return text == QLatin1String("kivi") || text == QLatin1String("kivi.exe") || text == QLatin1String("kivi.app.exe")
        || text == QLatin1String("kivi.desktop");
}

QString fallbackLabel(const QString &fileName) {
    QString text = fileName.trimmed();
    if (text.isEmpty())
        return QStringLiteral("this app");
    const QString suffixes[] = {QStringLiteral(".desktop"), QStringLiteral(".exe"), QStringLiteral(".lnk")};
    for (const QString &suffix : suffixes) {
        if (endsWithCi(text, suffix) && text.size() > suffix.size()) {
            text = text.left(text.size() - suffix.size()).trimmed();
            break;
        }
    }
    if (text.isEmpty())
        return QStringLiteral("this app");
    text[0] = text.at(0).toUpper();
    return text;
}

StylesAppChoice rejected(const QString &fileName) {
    StylesAppChoice choice;
    choice.notice = QStringLiteral("We couldn't add %1.").arg(fallbackLabel(fileName));
    return choice;
}

QString unescapeDesktop(const QString &raw) {
    QString out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        if (raw.at(i) == QLatin1Char('\\') && i + 1 < raw.size()) {
            const QChar next = raw.at(++i);
            if (next == QLatin1Char('s'))
                out += QLatin1Char(' ');
            else if (next == QLatin1Char('n'))
                out += QLatin1Char('\n');
            else if (next == QLatin1Char('t'))
                out += QLatin1Char('\t');
            else if (next == QLatin1Char('r'))
                out += QLatin1Char('\r');
            else if (next == QLatin1Char('\\'))
                out += QLatin1Char('\\');
            else
                out += next;
        } else {
            out += raw.at(i);
        }
    }
    return out.trimmed();
}

struct DesktopFields {
    QString name;
    QString localizedName;
    QString startupWmClass;
    QString exec;
};

DesktopFields readDesktopEntry(const QString &path) {
    DesktopFields fields;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fields;
    const QString text = QString::fromUtf8(file.read(1024 * 1024));
    bool inEntry = true;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            inEntry = trimmed.mid(1, trimmed.size() - 2).trimmed() == QLatin1String("Desktop Entry");
            continue;
        }
        if (!inEntry)
            continue;
        const int eq = trimmed.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = trimmed.left(eq).trimmed();
        const QString value = unescapeDesktop(trimmed.mid(eq + 1));
        if (key == QLatin1String("Name")) {
            if (fields.name.isEmpty())
                fields.name = value;
        } else if (key.startsWith(QLatin1String("Name[")) && fields.localizedName.isEmpty()) {
            fields.localizedName = value;
        } else if (key == QLatin1String("StartupWMClass") && fields.startupWmClass.isEmpty()) {
            fields.startupWmClass = value;
        } else if (key == QLatin1String("Exec") && fields.exec.isEmpty()) {
            fields.exec = value;
        }
    }
    if (fields.name.isEmpty())
        fields.name = fields.localizedName;
    return fields;
}

QString firstExecToken(const QString &exec) {
    const QString text = exec.trimmed();
    if (text.isEmpty())
        return {};
    if (text.at(0) == QLatin1Char('"')) {
        const int end = text.indexOf(QLatin1Char('"'), 1);
        return end < 0 ? text.mid(1) : text.mid(1, end - 1);
    }
    const int space = text.indexOf(QLatin1Char(' '));
    return space < 0 ? text : text.left(space);
}

QString desktopId(const QString &fileName) {
    QString id = fileName;
    const QString suffix = QStringLiteral(".desktop");
    if (endsWithCi(id, suffix) && id.size() > suffix.size())
        id.chop(suffix.size());
    return id.trimmed().toLower();
}

StylesAppChoice accepted(const QString &key, const QString &displayName) {
    StylesAppChoice choice;
    choice.accepted = true;
    choice.identityKey = key;
    choice.displayName = displayName;
    return choice;
}

} // namespace

StylesAppChoice acceptStylesAppChoice(const QString &path) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty())
        return rejected({});

    const QFileInfo info(trimmed);
    const QString fileName = info.fileName();
    if (isKiviKey(fileName) || isKiviKey(desktopId(fileName)))
        return rejected(fileName);
    if (endsWithCi(fileName, QStringLiteral(".lnk")) || endsWithCi(fileName, QStringLiteral(".exe")))
        return rejected(fileName);
    if (!info.exists() || !info.isFile())
        return rejected(fileName);

    const QString resolvedName = QFileInfo(info.canonicalFilePath()).fileName();
    if (isKiviKey(resolvedName))
        return rejected(fileName);

    if (endsWithCi(fileName, QStringLiteral(".desktop"))) {
        const DesktopFields fields = readDesktopEntry(info.absoluteFilePath());
        const QString fromClass = fields.startupWmClass.trimmed().toLower();
        const QString key = fromClass.isEmpty() ? desktopId(fileName) : fromClass;
        if (key.isEmpty() || isKiviKey(key) || isKiviKey(QFileInfo(firstExecToken(fields.exec)).fileName()))
            return rejected(fileName);
        const QString displayName = fields.name.isEmpty() ? fallbackLabel(fileName) : fields.name;
        return accepted(key, displayName);
    }

    if (info.isExecutable()) {
        const QString key = fileName.trimmed().toLower();
        if (key.isEmpty() || isKiviKey(key))
            return rejected(fileName);
        return accepted(key, fallbackLabel(fileName));
    }

    return rejected(fileName);
}

} // namespace Kivi
