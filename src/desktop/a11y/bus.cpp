#include "desktop/a11y/bus.h"

#include "core/timings.h"
#include "desktop/loop.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QHash>
#include <QLocalSocket>
#include <QThread>

#include <atomic>
#include <memory>
#include <optional>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace kivi::desktop {
namespace {

QString unescape(const QString &value) {
    const QByteArray raw = value.toUtf8();
    QByteArray out;
    for (int i = 0; i < raw.size(); ++i) {
        if (raw.at(i) == '%' && i + 2 < raw.size()) {
            out.append(QByteArray::fromHex(raw.mid(i + 1, 2)));
            i += 2;
        } else {
            out.append(raw.at(i));
        }
    }
    return QString::fromUtf8(out);
}

QHash<QString, QString> addressFields(const QString &address) {
    QHash<QString, QString> fields;
    const int colon = address.indexOf(QLatin1Char(':'));
    if (colon < 0)
        return fields;
    fields.insert(QStringLiteral("transport"), address.left(colon));
    for (const QString &part : address.mid(colon + 1).split(QLatin1Char(','))) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq > 0)
            fields.insert(part.left(eq), unescape(part.mid(eq + 1)));
    }
    return fields;
}

bool abstractListening(const QByteArray &name, int budgetMs) {
    if (name.isEmpty() || name.size() + 2 > int(sizeof(sockaddr_un{}.sun_path)))
        return true;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    const int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, name.constData(), size_t(name.size()));
    const socklen_t length = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    const int rc = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), length);
    bool ok = rc == 0;
    if (rc < 0 && errno == EINPROGRESS) {
        pollfd waiting{fd, POLLOUT, 0};
        if (::poll(&waiting, 1, budgetMs) > 0) {
            int error = 0;
            socklen_t size = sizeof(error);
            ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size);
            ok = error == 0;
        }
    }
    ::close(fd);
    return ok;
}

bool peerListening(const QString &address, int budgetMs) {
    const QHash<QString, QString> fields = addressFields(address);
    const QString transport = fields.value(QStringLiteral("transport"));
    if (transport == QLatin1String("unix") && fields.contains(QStringLiteral("path"))) {
        const QString path = fields.value(QStringLiteral("path"));
        if (!QFile::exists(path))
            return false;
        QLocalSocket socket;
        socket.connectToServer(path);
        const bool ok = socket.waitForConnected(qMax(1, budgetMs));
        socket.disconnectFromServer();
        return ok;
    }
    if (transport == QLatin1String("unix") && fields.contains(QStringLiteral("abstract")))
        return abstractListening(fields.value(QStringLiteral("abstract")).toUtf8(), budgetMs);
    return true;
}

struct Attempt {
    QString name;
    std::atomic<bool> abandon{false};
    std::atomic<bool> ok{false};
    std::atomic<bool> done{false};
};

struct Link {
    QString name;
    QString address;
    std::optional<QDBusConnection> bus;
    std::shared_ptr<Attempt> attempt;
    QThread *thread = nullptr;

    void reap() {
        if (attempt && attempt->done.load() && attempt->abandon.load())
            QDBusConnection::disconnectFromBus(attempt->name);
        if (thread && thread->wait(0)) {
            delete thread;
            thread = nullptr;
            attempt.reset();
        } else if (attempt && attempt->done.load()) {
            attempt.reset();
        }
    }

    ~Link() {
        if (attempt)
            attempt->abandon.store(true);
        reap();
        if (thread) {
            QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
            thread = nullptr;
        }
        if (!name.isEmpty())
            QDBusConnection::disconnectFromBus(name);
    }
};

} // namespace

int leftMs(const QElapsedTimer &clock, int budgetMs) {
    return int(qMax<qint64>(0, qint64(budgetMs) - clock.elapsed()));
}

int callTimeout(int remaining) {
    if (remaining <= Kivi::kTimings.desktop.accessibilityCallSlack)
        return 0;
    return qMin(remaining - Kivi::kTimings.desktop.accessibilityCallSlack, Kivi::kTimings.desktop.accessibilityCall);
}

struct AtspiBus::State {
    QElapsedTimer clock;
    Link a11y;
    Link session;

    int remaining(int budgetMs) const { return clock.isValid() ? leftMs(clock, budgetMs) : budgetMs; }

    bool openLink(Link &link, const QString &address, int budgetMs) {
        if (address.isEmpty() || budgetMs <= 0)
            return false;
        link.reap();
        if (link.bus && link.address == address && link.bus->isConnected())
            return true;
        if (link.thread && link.thread->isRunning())
            return finish(link, address, budgetMs);
        const int left = remaining(budgetMs);
        if (left <= 0)
            return false;
        if (link.bus && link.address != address) {
            QDBusConnection::disconnectFromBus(link.name);
            link.bus.reset();
            link.name.clear();
            link.address.clear();
        }
        if (!peerListening(address, qMin(left, Kivi::kTimings.desktop.accessibilityPeer)))
            return false;
        static QAtomicInt serial;
        auto attempt = std::make_shared<Attempt>();
        attempt->name = QStringLiteral("kivi-atspi-%1-%2").arg(QCoreApplication::applicationPid()).arg(
            serial.fetchAndAddRelaxed(1));
        const QString name = attempt->name;
        link.thread = QThread::create([attempt, address] {
            // Hello has no timeout in libdbus. Closing the socket is what unblocks it.
            QDBusConnection bus = QDBusConnection::connectToBus(address, attempt->name);
            const bool connected = bus.isConnected();
            attempt->ok.store(connected);
            if (attempt->abandon.load()) {
                if (connected)
                    QDBusConnection::disconnectFromBus(attempt->name);
                attempt->ok.store(false);
            }
            attempt->done.store(true);
        });
        link.attempt = attempt;
        link.thread->start();
        return finish(link, address, budgetMs) && link.name == name;
    }

    bool finish(Link &link, const QString &address, int budgetMs) {
        const int wait = leftMs(clock, budgetMs);
        if (!link.attempt)
            return false;
        const int patience = qMax(0, wait - Kivi::kTimings.desktop.accessibilityCallSlack);
        const bool done = waitUntil([attempt = link.attempt] { return attempt->done.load(); }, patience);
        if (!done || !link.attempt->ok.load()) {
            if (link.attempt)
                link.attempt->abandon.store(true);
            return false;
        }
        link.name = link.attempt->name;
        link.address = address;
        link.bus = QDBusConnection(link.name);
        link.reap();
        return link.bus && link.bus->isConnected();
    }

    CallReply call(const Link &link, const QString &service, const QString &path, const QString &interface,
                   const QString &method, const QVariantList &arguments, int left) {
        CallReply reply;
        const int timeout = callTimeout(left);
        if (timeout <= 0 || !link.bus || !link.bus->isConnected()) {
            reply.timedOut = timeout <= 0;
            return reply;
        }
        QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
        message.setArguments(arguments);
        const QDBusMessage returned = link.bus->call(message, QDBus::Block, timeout);
        if (returned.type() != QDBusMessage::ReplyMessage) {
            reply.timedOut = returned.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout")
                             || returned.errorName().endsWith(QLatin1String("NoReply"));
            return reply;
        }
        reply.ok = true;
        reply.args = returned.arguments();
        return reply;
    }

    QString sessionAddress(int budgetMs) {
        QString sessionBus = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
        if (sessionBus.isEmpty()) {
            const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
            if (!runtime.isEmpty())
                sessionBus = QStringLiteral("unix:path=%1/bus").arg(runtime);
        }
        if (sessionBus.isEmpty() || !openLink(session, sessionBus, budgetMs))
            return {};
        const CallReply reply = call(session, QStringLiteral("org.a11y.Bus"), QStringLiteral("/org/a11y/bus"),
                                     QStringLiteral("org.a11y.Bus"), QStringLiteral("GetAddress"), {},
                                     remaining(budgetMs));
        if (!reply.ok || reply.args.isEmpty())
            return {};
        return reply.args.constFirst().toString();
    }

    bool open(int budgetMs) {
        const QString env = qEnvironmentVariable("AT_SPI_BUS_ADDRESS");
        const QString address = env.isEmpty() ? sessionAddress(budgetMs) : env;
        if (address.isEmpty())
            return false;
        return openLink(a11y, address, budgetMs);
    }
};

AtspiBus::AtspiBus() : m_state(std::make_unique<State>()) {}

AtspiBus::~AtspiBus() = default;

void AtspiBus::start(const QElapsedTimer &clock) { m_state->clock = clock; }

bool AtspiBus::open(int budgetMs) { return m_state->open(budgetMs); }

CallReply AtspiBus::call(const QString &service, const QString &path, const QString &interface, const QString &method,
                         const QVariantList &arguments, int remaining) {
    return m_state->call(m_state->a11y, service, path, interface, method, arguments, remaining);
}

} // namespace kivi::desktop
