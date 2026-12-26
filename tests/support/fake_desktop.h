#pragma once

#include "files.h"

#include <QStringList>

namespace support {

inline QByteArray fakeWlPaste(const QString &clipboardFile, const QByteArray &types = "text/plain;charset=utf-8") {
    const QByteArray file = "'" + clipboardFile.toUtf8() + "'";
    return "#!/bin/bash\ntypes='" + types + "'\n"
           "if [ \"$1\" = \"--list-types\" ]; then\n"
           "  if [ -f " + file + " ]; then echo \"$types\"; fi\n"
           "  exit 0\nfi\n"
           "args=\"$*\"\n"
           "type=$(grep -x 'text/plain;charset=utf-8' <<<\"$types\" || head -n 1 <<<\"$types\")\n"
           "[[ $args == *'--type '* ]] && type=${args##*--type }\n"
           "if [[ $type == text/html ]]; then printf '<b>rich</b>'; else cat " + file + " 2>/dev/null || exit 0; fi\n"
           "if [[ $type == text/* && $args != *--no-newline* ]]; then echo; fi\n";
}

inline QString returnKeyArgs() {
    QStringList args;
    for (int placeholder = 0x2460; placeholder <= 0x247a; ++placeholder)
        args << QStringLiteral("-p U%1").arg(placeholder, 0, 16);
    args << QStringLiteral("-k Return -p VoidSymbol");
    return args.join(' ');
}

inline QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

inline bool writeFakeDesktopTools(const QString &bin, const QString &dir) {
    if (!QDir().mkpath(bin))
        return false;
    const QString hyprFile = dir + "/activewindow.json";
    if (!write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"))
        return false;
    return writeExecutable(bin + "/hyprctl", "#!/bin/bash\ncat '" + hyprFile.toUtf8() + "'\n")
           && writeExecutable(bin + "/wl-paste", "#!/bin/bash\nexit 0\n")
           && writeExecutable(bin + "/wl-copy", "#!/bin/bash\ncat >/dev/null\nexit 0\n")
           && writeExecutable(bin + "/wtype", "#!/bin/bash\nexit 0\n");
}

// Makes the fake desktop hand out a selection when edit mode copies it.
inline bool writeFakeSelection(const QString &dir) {
    const QByteArray clipboard = "'" + (dir + "/clipboard").toUtf8() + "'";
    return writeExecutable(dir + "/bin/wtype", "#!/bin/bash\necho 'selected words' >" + clipboard + "\n")
           && writeExecutable(dir + "/bin/wl-paste", "#!/bin/bash\ncat " + clipboard + " 2>/dev/null\nexit 0\n")
           && writeExecutable(dir + "/bin/wl-copy", "#!/bin/bash\ncat >" + clipboard + "\n");
}

} // namespace support
