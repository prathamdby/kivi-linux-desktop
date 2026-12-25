#pragma once

#include "desktop/backends.h"

#include <functional>

namespace kivi::desktop {

// Asks the clipboard's owner for one format. Nothing when it does not hand it over.
using FormatReader = std::function<std::optional<QByteArray>(const QString &mime)>;

// Every format the owner hands over, in the order offered. Text and pictures
// are asked for first, so a slow owner costs only the rest.
ClipboardContent readFormats(const QStringList &mimes, const FormatReader &read);

} // namespace kivi::desktop
