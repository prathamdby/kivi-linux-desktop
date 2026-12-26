#pragma once

#include "core/paths.h"
#include "core/timings.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QFile>
#include <QHash>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <thread>
#include <unistd.h>

namespace support {

using namespace Qt::StringLiterals;

// The portal keeps these waits private. They belong in Timings.
// Short, so that the timeouts pass while a test waits.
constexpr int kPortalDialogMs = 1500;
constexpr int kPortalIdleMs = 400;
constexpr int kPortalTransferDelayMs = 150;

constexpr uint kKeyboardDevice = 1;
constexpr uint kPersistUntilRevoked = 2;
constexpr int kPipeBytes = 4096;

inline const QString kPortalService = u"org.freedesktop.portal.Desktop"_s;
inline const QString kPortalPath = u"/org/freedesktop/portal/desktop"_s;
inline const QString kRemoteDesktop = u"org.freedesktop.portal.RemoteDesktop"_s;
inline const QString kClipboard = u"org.freedesktop.portal.Clipboard"_s;
inline const QString kRegistry = u"org.freedesktop.host.portal.Registry"_s;
inline const QString kRequest = u"org.freedesktop.portal.Request"_s;
inline const QString kSession = u"org.freedesktop.portal.Session"_s;
inline const QString kProperties = u"org.freedesktop.DBus.Properties"_s;

inline QString tokenFile() {
    return KiviPaths::dataDir() + u"/remote-desktop-token"_s;
}

inline QVariantMap mapAt(const QVariantList &arguments, int index) {
    if (index < 0 || index >= arguments.size())
        return {};
    const QVariant &value = arguments.at(index);
    if (value.metaType() != QMetaType::fromType<QDBusArgument>())
        return value.toMap();
    QVariantMap map;
    QDBusArgument argument = value.value<QDBusArgument>();
    argument >> map;
    return map;
}

inline QString pathOf(const QVariant &value) {
    if (value.metaType() == QMetaType::fromType<QDBusObjectPath>())
        return value.value<QDBusObjectPath>().path();
    return value.toString();
}

inline QString senderToken(QString sender) {
    if (sender.startsWith(QLatin1Char(':')))
        sender.remove(0, 1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return sender;
}

inline QByteArray readPipe(int fd, int delay) {
    if (delay > 0) {
        pollfd paused{fd, 0, 0};
        ::poll(&paused, 1, delay);
    }
    QByteArray data;
    char buffer[8192];
    while (true) {
        pollfd waiting{fd, POLLIN, 0};
        if (::poll(&waiting, 1, Kivi::kTimings.ipc.reply) <= 0)
            break;
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got <= 0)
            break;
        data.append(buffer, int(got));
    }
    ::close(fd);
    return data;
}

// Speaks the RemoteDesktop and Clipboard portals on the session bus.
class FakePortal : public QDBusVirtualObject {
public:
    struct Call {
        QString path;
        QString interface;
        QString member;
        QString signature;
        QVariantList arguments;
    };
    struct Transfer {
        bool eof = false;
        bool writeDone = false;
        bool writeDoneBeforeEof = false;
        bool success = false;
        QByteArray bytes;
    };

    uint remoteDesktopVersion = 2;
    uint clipboardVersion = 1;
    bool offerRemoteDesktop = true;
    bool offerClipboard = true;
    int startResponse = 0;
    uint devices = kKeyboardDevice;
    bool clipboardEnabled = true;
    QString restoreToken = u"token-1"_s;
    bool sessionHandleIsObjectPath = false;
    int failNotify = -1;
    int readDelayMs = 0;
    // The portal closed its read end without taking the bytes, as a cancelled transfer does.
    bool closeReadUnread = false;
    bool reportOwnerOnStart = false;
    QStringList offeredMimes;
    QHash<QString, QByteArray> offeredBytes;
    QString sessionPath;
    QList<Call> calls;

    bool start(QString *error) {
        bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            *error = u"session bus is not connected"_s;
            return false;
        }
        if (!bus.registerService(kPortalService)) {
            *error = bus.lastError().message();
            return false;
        }
        if (!bus.registerVirtualObject(kPortalPath, this, QDBusConnection::SubPath)) {
            *error = bus.lastError().message();
            return false;
        }
        return true;
    }

    bool prepare() {
        calls.clear();
        remoteDesktopVersion = 2;
        clipboardVersion = 1;
        offerRemoteDesktop = true;
        offerClipboard = true;
        startResponse = 0;
        devices = kKeyboardDevice;
        clipboardEnabled = true;
        restoreToken = u"token-1"_s;
        sessionHandleIsObjectPath = false;
        failNotify = -1;
        readDelayMs = 0;
        closeReadUnread = false;
        reportOwnerOnStart = false;
        offeredMimes.clear();
        offeredBytes.clear();
        notifyCount = 0;
        {
            std::lock_guard<std::mutex> lock(transferMutex);
            transfers.clear();
        }
        QFile::remove(tokenFile());
        return readersDone();
    }

    bool readersDone() const { return readers.load() == 0; }

    int count(const QString &member) const {
        int found = 0;
        for (const Call &call : calls) {
            if (call.member == member)
                ++found;
        }
        return found;
    }

    Call callAt(const QString &member, int nth = 0) const {
        int seen = 0;
        for (const Call &call : calls) {
            if (call.member == member && seen++ == nth)
                return call;
        }
        return {};
    }

    QString methods() const {
        QStringList lines;
        for (const Call &call : calls)
            lines << call.interface + QLatin1Char('.') + call.member + QLatin1Char(' ') + call.signature + u" @ "_s
                          + call.path;
        return lines.join(QLatin1Char('\n'));
    }

    Transfer transfer(uint serial) const {
        std::lock_guard<std::mutex> lock(transferMutex);
        return transfers.value(serial);
    }

    void emitOwner(const QStringList &mimes, bool ours, bool wrap) {
        QVariantMap options;
        if (wrap) {
            QDBusArgument nested;
            nested.beginStructure();
            nested << mimes;
            nested.endStructure();
            options.insert(u"mime_types"_s, QVariant::fromValue(nested));
        } else {
            options.insert(u"mime_types"_s, mimes);
        }
        options.insert(u"session_is_owner"_s, ours);
        QDBusMessage signal = QDBusMessage::createSignal(kPortalPath, kClipboard, u"SelectionOwnerChanged"_s);
        signal << QVariant::fromValue(QDBusObjectPath(sessionPath)) << options;
        bus.send(signal);
    }

    void emitTransfer(const QString &mime, uint serial) {
        QDBusMessage signal = QDBusMessage::createSignal(kPortalPath, kClipboard, u"SelectionTransfer"_s);
        signal << QVariant::fromValue(QDBusObjectPath(sessionPath)) << mime << serial;
        bus.send(signal);
    }

    void emitClosed() {
        QDBusMessage signal = QDBusMessage::createSignal(sessionPath, kSession, u"Closed"_s);
        signal << QVariantMap{};
        bus.send(signal);
    }

    QString introspect(const QString &) const override { return u"<node/>"_s; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        bus = connection;
        if (message.type() != QDBusMessage::MethodCallMessage)
            return false;
        calls.append(
            {message.path(), message.interface(), message.member(), message.signature(), message.arguments()});
        if (answer(message, connection))
            return true;
        connection.send(message.createErrorReply(QDBusError::UnknownMethod, message.member()));
        return true;
    }

private:
    bool answer(const QDBusMessage &message, const QDBusConnection &connection) {
        const QString member = message.member();
        if (member == u"Introspect"_s || member == u"Ping"_s) {
            connection.send(message.createReply(member == u"Introspect"_s ? u"<node/>"_s : QString()));
            return true;
        }
        if (message.interface() == kProperties && member == u"Get"_s)
            return replyVersion(message, connection);
        if (message.interface() == kRegistry && member == u"Register"_s) {
            connection.send(message.createReply());
            return true;
        }
        if (message.interface() == kRemoteDesktop && member == u"CreateSession"_s)
            return replyCreateSession(message, connection);
        if (message.interface() == kRemoteDesktop && member == u"SelectDevices"_s)
            return replyGranted(message, connection, mapAt(message.arguments(), 1));
        if (message.interface() == kRemoteDesktop && member == u"Start"_s)
            return replyStart(message, connection);
        if (message.interface() == kRemoteDesktop
            && (member == u"NotifyKeyboardKeycode"_s || member == u"NotifyKeyboardKeysym"_s))
            return replyNotify(message, connection);
        if (answeredClipboard(message, connection))
            return true;
        if (message.interface() == kRequest && member == u"Close"_s) {
            connection.send(message.createReply());
            return true;
        }
        if (message.interface() == kSession && member == u"Close"_s) {
            connection.send(message.createReply());
            return true;
        }
        return false;
    }

    bool answeredClipboard(const QDBusMessage &message, const QDBusConnection &connection) {
        if (message.interface() != kClipboard)
            return false;
        const QString member = message.member();
        if (member == u"RequestClipboard"_s || member == u"SetSelection"_s || member == u"SelectionWriteDone"_s) {
            if (member == u"SelectionWriteDone"_s)
                noteWriteDone(message);
            connection.send(message.createReply());
            return true;
        }
        if (member == u"SelectionRead"_s)
            return replyRead(message, connection);
        if (member == u"SelectionWrite"_s)
            return replyWrite(message, connection);
        return false;
    }

    bool replyVersion(const QDBusMessage &message, const QDBusConnection &connection) {
        const QString interface = message.arguments().value(0).toString();
        uint version = 0;
        if (interface == kRemoteDesktop && offerRemoteDesktop)
            version = remoteDesktopVersion;
        else if (interface == kClipboard && offerClipboard)
            version = clipboardVersion;
        else if (interface == kRegistry)
            version = 1;
        else {
            connection.send(message.createErrorReply(QDBusError::InvalidArgs, interface));
            return true;
        }
        connection.send(message.createReply(QVariant::fromValue(QDBusVariant(QVariant(version)))));
        return true;
    }

    QString requestPathFor(const QDBusMessage &message, const QString &handle) const {
        return u"%1/request/%2/%3"_s.arg(kPortalPath, senderToken(message.service()), handle);
    }

    bool replyRequest(const QDBusMessage &message, const QDBusConnection &connection, const QVariantMap &options,
                      int code, const QVariantMap &results) {
        const QString path = requestPathFor(message, options.value(u"handle_token"_s).toString());
        connection.send(message.createReply(QVariant::fromValue(QDBusObjectPath(path))));
        if (code < 0)
            return true;
        QDBusMessage signal = QDBusMessage::createSignal(path, kRequest, u"Response"_s);
        signal << uint(qMax(code, 0)) << results;
        connection.send(signal);
        return true;
    }

    bool replyCreateSession(const QDBusMessage &message, const QDBusConnection &connection) {
        const QVariantMap options = mapAt(message.arguments(), 0);
        sessionPath = u"%1/session/%2/%3"_s.arg(kPortalPath, senderToken(message.service()),
                                                 options.value(u"session_handle_token"_s).toString());
        QVariantMap results;
        if (sessionHandleIsObjectPath)
            results.insert(u"session_handle"_s, QVariant::fromValue(QDBusObjectPath(sessionPath)));
        else
            results.insert(u"session_handle"_s, sessionPath);
        return replyRequest(message, connection, options, 0, results);
    }

    bool replyGranted(const QDBusMessage &message, const QDBusConnection &connection, const QVariantMap &options) {
        return replyRequest(message, connection, options, 0, {});
    }

    bool replyStart(const QDBusMessage &message, const QDBusConnection &connection) {
        QVariantMap results;
        if (startResponse == 0) {
            results.insert(u"devices"_s, devices);
            results.insert(u"clipboard_enabled"_s, clipboardEnabled);
            if (!restoreToken.isEmpty())
                results.insert(u"restore_token"_s, restoreToken);
        }
        const bool ok = replyRequest(message, connection, mapAt(message.arguments(), 2), startResponse, results);
        if (ok && startResponse == 0 && reportOwnerOnStart)
            emitOwner(offeredMimes, false, false);
        return ok;
    }

    bool replyNotify(const QDBusMessage &message, const QDBusConnection &connection) {
        const int index = notifyCount++;
        if (index == failNotify) {
            connection.send(message.createErrorReply(QDBusError::Failed, u"rejected"_s));
            return true;
        }
        connection.send(message.createReply());
        return true;
    }

    bool replyRead(const QDBusMessage &message, const QDBusConnection &connection) {
        int fds[2] = {-1, -1};
        if (pipe2(fds, O_CLOEXEC) != 0) {
            connection.send(message.createErrorReply(QDBusError::Failed, u"pipe"_s));
            return true;
        }
        const QByteArray data = offeredBytes.value(message.arguments().value(1).toString());
        const char *bytes = data.constData();
        qsizetype left = data.size();
        while (left > 0) {
            const ssize_t wrote = ::write(fds[1], bytes, size_t(left));
            if (wrote < 0 && errno == EINTR)
                continue;
            if (wrote <= 0)
                break;
            bytes += wrote;
            left -= wrote;
        }
        ::close(fds[1]);
        QDBusMessage reply = message.createReply();
        reply << QVariant::fromValue(QDBusUnixFileDescriptor(fds[0]));
        ::close(fds[0]);
        connection.send(reply);
        return true;
    }

    bool replyWrite(const QDBusMessage &message, const QDBusConnection &connection) {
        int fds[2] = {-1, -1};
        if (pipe2(fds, O_CLOEXEC) != 0) {
            connection.send(message.createErrorReply(QDBusError::Failed, u"pipe"_s));
            return true;
        }
        // A write larger than the pipe has to block until something reads, so a
        // WriteDone that races ahead of the bytes is visible.
        fcntl(fds[0], F_SETPIPE_SZ, kPipeBytes);
        const uint serial = message.arguments().value(1).toUInt();
        if (closeReadUnread) {
            ::close(fds[0]);
            {
                std::lock_guard<std::mutex> lock(transferMutex);
                Transfer &done = transfers[serial];
                done.eof = true;
            }
            QDBusMessage reply = message.createReply();
            reply << QVariant::fromValue(QDBusUnixFileDescriptor(fds[1]));
            ::close(fds[1]);
            connection.send(reply);
            return true;
        }
        const int delay = readDelayMs;
        readers.fetch_add(1);
        std::thread([this, fd = fds[0], serial, delay] {
            struct Guard {
                FakePortal *portal;
                ~Guard() { portal->readers.fetch_sub(1); }
            } guard{this};
            const QByteArray data = readPipe(fd, delay);
            std::lock_guard<std::mutex> lock(transferMutex);
            Transfer &done = transfers[serial];
            done.bytes = data;
            done.eof = true;
        }).detach();
        QDBusMessage reply = message.createReply();
        reply << QVariant::fromValue(QDBusUnixFileDescriptor(fds[1]));
        ::close(fds[1]);
        connection.send(reply);
        return true;
    }

    void noteWriteDone(const QDBusMessage &message) {
        const uint serial = message.arguments().value(1).toUInt();
        std::lock_guard<std::mutex> lock(transferMutex);
        Transfer &done = transfers[serial];
        done.writeDone = true;
        done.success = message.arguments().value(2).toBool();
        if (!done.eof)
            done.writeDoneBeforeEof = true;
    }

    QDBusConnection bus = QDBusConnection(QString());
    int notifyCount = 0;
    std::atomic<int> readers{0};
    mutable std::mutex transferMutex;
    QHash<uint, Transfer> transfers;
};

} // namespace support
