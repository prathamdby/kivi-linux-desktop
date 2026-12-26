#include "core/style_names.h"

namespace Kivi {

QString normalizeStyleCard(const QString &card) {
    const QString value = card.trimmed().toLower();
    if (value == QLatin1String("formal"))
        return QStringLiteral("formal");
    if (value == QLatin1String("custom") || value == QLatin1String("free_flowing"))
        return QStringLiteral("custom");
    return QStringLiteral("standard");
}

QString normalizeStyleRuleScope(const QString &scope) {
    const QString value = scope.trimmed().toLower();
    if (value == QLatin1String("persona"))
        return QStringLiteral("persona");
    if (value == QLatin1String("app"))
        return QStringLiteral("app");
    return QStringLiteral("everywhere");
}

QString normalizeStylePersonaSlug(const QString &slug) {
    const QString trimmed = slug.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QStringLiteral("default"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("global");
    return trimmed;
}

} // namespace Kivi
