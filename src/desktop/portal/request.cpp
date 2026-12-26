#include "desktop/portal/request.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/targets.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QPointer>
#include <QTimer>

namespace kivi::desktop::portal {

namespace {

class Answer : public QObject {
    Q_OBJECT
public:
    std::optional<Response> response;

public slots:
    void arrived(uint code, const QVariantMap &results) { response = Response{code == 0, results}; }
};

class Later : public QObject {
    Q_OBJECT
public:
    explicit Later(QObject *parent) : QObject(parent) {}

    std::function<void(std::optional<Response>)> done;

    void finish(std::optional<Response> response) {
        if (m_finished)
            return;
        m_finished = true;
        auto callback = std::move(done);
        QPointer<Later> self(this);
        if (callback)
            callback(std::move(response));
        if (self)
            self->deleteLater();
    }

public slots:
    void arrived(uint code, const QVariantMap &results) { finish(Response{code == 0, results}); }

private:
    bool m_finished = false;
};

QString requestPath(const QDBusConnection &connection, const QString &handle) {
    QString sender = connection.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return QStringLiteral("%1/request/%2/%3").arg(QLatin1String(kPath), sender, handle);
}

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
    const QString path = requestPath(connection, handle);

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

QObject *callLater(const QString &interface, const QString &method, const QVariantList &arguments,
                   QVariantMap options, int timeoutMs, QObject *context,
                   std::function<void(std::optional<Response>)> done) {
    auto *later = new Later(context);
    later->done = std::move(done);
    QDBusConnection connection = bus();
    const QString handle = token();
    const QString path = requestPath(connection, handle);
    const bool listening = connection.connect(QLatin1String(kService), path,
                                               QStringLiteral("org.freedesktop.portal.Request"),
                                               QStringLiteral("Response"), later, SLOT(arrived(uint, QVariantMap)));
    if (!listening) {
        QTimer::singleShot(0, later, [later] { later->finish(std::nullopt); });
        return later;
    }

    options.insert(QStringLiteral("handle_token"), handle);
    QDBusMessage message = QDBusMessage::createMethodCall(QLatin1String(kService), QLatin1String(kPath),
                                                          interface, method);
    QVariantList all = arguments;
    all.append(options);
    message.setArguments(all);
    QDBusPendingCall pending = connection.asyncCall(message, Kivi::kTimings.desktop.portalReply);
    auto *watcher = new QDBusPendingCallWatcher(pending, later);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, later, [later](QDBusPendingCallWatcher *call) {
        const bool failed = call->reply().type() != QDBusMessage::ReplyMessage;
        call->deleteLater();
        if (failed)
            later->finish(std::nullopt);
    });

    auto *timer = new QTimer(later);
    timer->setSingleShot(true);
    timer->setInterval(timeoutMs);
    QObject::connect(timer, &QTimer::timeout, later, [later] { later->finish(std::nullopt); });
    timer->start();
    return later;
}

} // namespace kivi::desktop::portal

#include "desktop/portal/request.moc"
