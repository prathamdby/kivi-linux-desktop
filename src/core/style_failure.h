#pragma once

#include <QByteArray>
#include <QString>

namespace Kivi {

// How a failed Styles request is explained (Windows StylesV3Store.Kind).
enum class StyleFailure { Offline, Unreachable, Server, Session, RouteMissing, StyleGone, Refused };

// status 0 means no response arrived; offline then tells why.
StyleFailure styleFailureKind(int status, const QByteArray &body, bool offline);

QString styleFailureCause(StyleFailure failure);

// StylesV3Store.FailureMessage: action is the sentence saying what did not happen.
QString styleFailureMessage(StyleFailure failure, const QString &action);

// True when the message tells the person their styles were refreshed.
bool styleFailureOwesRead(StyleFailure failure);

} // namespace Kivi
