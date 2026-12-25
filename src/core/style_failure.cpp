#include "core/style_failure.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace Kivi {

StyleFailure styleFailureKind(int status, const QByteArray &body, bool offline) {
    if (status == 0)
        return offline ? StyleFailure::Offline : StyleFailure::Unreachable;
    if (status == 404) {
        // StylesWriteException.IsRouteMissing
        const QJsonValue error = QJsonDocument::fromJson(body).object().value(QStringLiteral("error"));
        const QString code = error.toString().toLower();
        if (!error.isString() || code == QLatin1String("not found")
            || code == QLatin1String("not_found"))
            return StyleFailure::RouteMissing;
        return StyleFailure::StyleGone;
    }
    if (status == 401)
        return StyleFailure::Session;
    if (status == 408)
        return StyleFailure::Unreachable;
    if (status >= 400 && status < 500 && status != 429)
        return StyleFailure::Refused;
    return StyleFailure::Server;
}

QString styleFailureCause(StyleFailure failure) {
    if (failure == StyleFailure::Offline)
        return QStringLiteral("You're offline. Connect to the internet and try again.");
    if (failure == StyleFailure::Unreachable)
        return QStringLiteral("We couldn't connect. Check your internet and try again.");
    return QStringLiteral("We had a problem on our side. Try again in a moment.");
}

QString styleFailureMessage(StyleFailure failure, const QString &action) {
    switch (failure) {
    case StyleFailure::Session:
        return QStringLiteral("You were signed out, so this didn't save. Sign in and try again.");
    case StyleFailure::RouteMissing:
        return QStringLiteral("Styles aren't available yet. Try again later.");
    case StyleFailure::StyleGone:
        return QStringLiteral(
            "That style was removed, so we refreshed your styles. Pick another one.");
    case StyleFailure::Refused:
        return action + QStringLiteral(" We refreshed your styles, so try again.");
    default:
        return action + QLatin1Char(' ') + styleFailureCause(failure);
    }
}

bool styleFailureOwesRead(StyleFailure failure) {
    return failure == StyleFailure::StyleGone || failure == StyleFailure::Refused;
}

} // namespace Kivi
