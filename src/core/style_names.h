#pragma once

#include <QString>

// The names the styles server takes; the window and the account both spell them.
namespace Kivi {

QString normalizeStyleCard(const QString &card);
QString normalizeStyleRuleScope(const QString &scope);
QString normalizeStylePersonaSlug(const QString &slug);

} // namespace Kivi
