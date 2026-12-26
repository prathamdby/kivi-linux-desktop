#pragma once

#include "core/ports.h"

#include <QString>
#include <QStringList>

namespace kivi::desktop {

inline Message note(const char *source, const QStringList &args = {}) {
    Message message;
    message.source = source;
    message.args = args;
    return message;
}

inline DesktopStatus line(bool ok, const char *detail, const QStringList &bindings = {},
                          const QStringList &args = {}) {
    DesktopStatus status;
    status.job = QStringLiteral("Shortcuts");
    status.ok = ok;
    status.detail = note(detail, args);
    status.bindings = bindings;
    return status;
}

} // namespace kivi::desktop
