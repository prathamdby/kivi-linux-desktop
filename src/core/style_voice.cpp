#include "core/style_voice.h"

namespace Kivi {

QString styleVoice(const QString &personaDisplayName, bool isGlobal) {
    const QString name = personaDisplayName.trimmed().toLower();
    if (isGlobal)
        return QStringLiteral("other");
    if (name == QLatin1String("developer"))
        return name;
    if (name == QLatin1String("work messaging") || name == QLatin1String("messaging")
        || name == QLatin1String("sales & support"))
        return QStringLiteral("work");
    if (name == QLatin1String("personal messaging"))
        return QStringLiteral("personal");
    if (name == QLatin1String("email") || name == QLatin1String("mail"))
        return QStringLiteral("email");
    return QStringLiteral("other");
}

QString styleVoiceTitle(const QString &voice) {
    if (voice == QLatin1String("developer"))
        return QStringLiteral("Developer");
    if (voice == QLatin1String("work"))
        return QStringLiteral("Work messaging");
    if (voice == QLatin1String("personal"))
        return QStringLiteral("Personal messaging");
    if (voice == QLatin1String("email"))
        return QStringLiteral("Email");
    return QStringLiteral("Other apps");
}

} // namespace Kivi
