#pragma once

#include <QString>

namespace Kivi::Account {

QString sanitizeCode(const QString &raw);
bool codeIsComplete(const QString &code);

} // namespace Kivi::Account
