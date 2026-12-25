#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>

class QObject;

// The request and response pattern of xdg-desktop-portal.
namespace kivi::desktop::portal {

inline constexpr char kService[] = "org.freedesktop.portal.Desktop";
inline constexpr char kPath[] = "/org/freedesktop/portal/desktop";
inline constexpr char kRemoteDesktop[] = "org.freedesktop.portal.RemoteDesktop";
inline constexpr char kClipboard[] = "org.freedesktop.portal.Clipboard";

struct Response {
    bool granted = false;
    QVariantMap results;
};

// Kivi's own session bus connection for portals, registered under its app id so
// grants are stored under that name. Sessions and their signals belong to it.
QDBusConnection bus();

// The interface's `version` property, 0 when the portal lacks the interface.
uint version(const QString &interface);

// Calls a method that answers through a Request object, serving events until the
// answer arrives. `arguments` come before the options, which get their
// handle_token. Nothing when the call failed or timed out.
std::optional<Response> call(const QString &interface, const QString &method, const QVariantList &arguments,
                             QVariantMap options, int timeoutMs);

// Starts the same kind of request and returns at once. `done` runs once on
// `context`'s thread, with the answer, or nothing if the call failed or
// `timeoutMs` passed. Destroying the returned object cancels that wait.
// The wait does not Close the request: closing a shortcut dialog makes KDE
// keep the shortcut with no key.
QObject *callLater(const QString &interface, const QString &method, const QVariantList &arguments,
                   QVariantMap options, int timeoutMs, QObject *context,
                   std::function<void(std::optional<Response>)> done);

// A method that answers at once, on the portal object.
QDBusMessage invoke(const QString &interface, const QString &method, const QVariantList &arguments);

// Sends any call on the portal's connection and waits for its reply, serving events.
QDBusMessage ask(const QDBusMessage &message);

// A token for a session or request, unique in this process.
QString token();

} // namespace kivi::desktop::portal
