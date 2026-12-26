#pragma once

#include "files.h"

#include <QString>
#include <QStringList>

namespace support {

// Arguments for a dbus-daemon that starts nothing on demand, so no installed
// portal or accessibility bus answers where a test put its fake, or nothing.
inline QStringList privateBusArguments(const QString &directory) {
    const QString config = directory + QStringLiteral("/private-bus.conf");
    write(config, "<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>"
                  "<policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>"
                  "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n");
    return {QStringLiteral("--config-file=") + config, QStringLiteral("--nofork"), QStringLiteral("--nopidfile")};
}

} // namespace support
