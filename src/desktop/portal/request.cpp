#include "desktop/portal/request.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/targets.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>

namespace kivi::desktop::portal {

namespace {

class Answer : public QObject {
    Q_OBJECT
public:
    std::optional<Response> response;

public slots:
    void arrived(uint code, const QVariantMap &results) { response = Response{code == 0, results}; }
};

// The reply message, serving events while it is on its way.
QDBusMessage send(QDBusConnection connection, const QDBusMessage &message) {
    QDBusPendingCall pending = connection.asyncCall(message, Kivi::kTimings.desktop.portalReply);
    const int patience = Kivi::kTimings.desktop.portalReply + Kivi::kTimings.desktop.portalReplySlack;
    waitUntil([&] { return pending.isFinished(); }, patience);
    return pending.reply();
}

} // namespace

QDBusConnection bus() {
    static const QDBusConnection connection = [] {
        QDBusConnection own = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                            QStringLiteral("kivi-portal"));
        QDBusMessage message = QDBusMessage::createMethodCall(
            QLatin1String(kService), QLatin1String(kPath),
            QStringLiteral("org.freedesktop.host.portal.Registry"), QStringLiteral("Register"));
        message << QString::fromLatin1(kAppId) << QVariantMap{};
        // Older portals have no registry and take the id from the systemd scope.
        send(own, message);
        return own;
    }();
    return connection;
}

uint version(const QString &interface) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QLatin1String(kService), QLatin1String(kPath), QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    message << interface << QStringLiteral("version");
    const QDBusMessage reply = send(bus(), message);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return 0;
    return reply.arguments().constFirst().value<QDBusVariant>().variant().toUInt();
}

QDBusMessage ask(const QDBusMessage &message) {
    return send(bus(), message);
}

QDBusMessage invoke(const QString &interface, const QString &method, const QVariantList &arguments) {
    QDBusMessage message = QDBusMessage::createMethodCall(QLatin1String(kService), QLatin1String(kPath),
                                                          interface, method);
    message.setArguments(arguments);
    return send(bus(), message);
}

QString token() {
    static int next = 0;
    return QStringLiteral("kivi_%1_%2").arg(QCoreApplication::applicationPid()).arg(++next);
}

std::optional<Response> call(const QString &interface, const QString &method, const QVariantList &arguments,
                             QVariantMap options, int timeoutMs) {
    QDBusConnection connection = bus();
    const QString handle = token();
    // The request path is known in advance, so no answer can slip past.
    QString sender = connection.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString path = QStringLiteral("%1/request/%2/%3").arg(QLatin1String(kPath), sender, handle);

    Answer answer;
    if (!connection.connect(QLatin1String(kService), path, QStringLiteral("org.freedesktop.portal.Request"),
                            QStringLiteral("Response"), &answer, SLOT(arrived(uint, QVariantMap))))
        return std::nullopt;

    options.insert(QStringLiteral("handle_token"), handle);
    QDBusMessage message = QDBusMessage::createMethodCall(QLatin1String(kService), QLatin1String(kPath),
                                                          interface, method);
    QVariantList all = arguments;
    all.append(options);
    message.setArguments(all);

    if (send(connection, message).type() != QDBusMessage::ReplyMessage)
        return std::nullopt;
    if (!waitUntil([&] { return answer.response.has_value(); }, timeoutMs)) {
        // Takes the dialog down with the request.
        send(connection, QDBusMessage::createMethodCall(QLatin1String(kService), path,
                                                        QStringLiteral("org.freedesktop.portal.Request"),
                                                        QStringLiteral("Close")));
    }
    return answer.response;
}

} // namespace kivi::desktop::portal

#include "desktop/portal/request.moc"
