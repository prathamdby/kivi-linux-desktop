#pragma once

#include <QString>

namespace kivi::account {

QString sanitizeCode(const QString &raw);
bool codeIsComplete(const QString &code);

} // namespace kivi::account
