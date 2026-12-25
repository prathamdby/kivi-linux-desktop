#pragma once

#include "core/types.h"

#include <QString>
#include <QStringList>

namespace kivi::core {

// Replaces %1..%99 in one pass. An argument is copied as text, so a "%1"
// inside it is not filled again.
QString fill(const QString &text, const QStringList &args);

// Translated with context "Kivi", then filled. Raw server text is returned as is.
QString shown(const Message &message);

} // namespace kivi::core
