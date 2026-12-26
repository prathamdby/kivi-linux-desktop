#pragma once

#include "core/message.h"

#include <QString>

namespace kivi::ui {

using core::shown;

// Indian digit groups: 12,34,567.
QString grouped(qint64 value);

// grouped(n), a space, then the translated one or many. one and many are English catalog keys.
QString counted(qint64 n, const char *one, const char *many);

// Runs of whitespace become one space.
QString collapsed(const QString &text);

// Cut to this many graphemes. A shorter string is returned as it is.
QString shortened(const QString &text, int graphemes);

} // namespace kivi::ui
