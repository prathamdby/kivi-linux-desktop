#include "desktop/portal/remote_desktop.h"

#include "core/paths.h"
#include "desktop/loop.h"
#include "desktop/pipe.h"
#include "desktop/portal/keycodes.h"
#include "desktop/portal/request.h"
#include "desktop/session.h"
#include "desktop/wayland/connection.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QSaveFile>
#include <QStringList>
#include <QTimer>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

// The session handling is adapted from Hex; see NOTICE.
namespace kivi::desktop {

namespace {

const QString kRemoteDesktop = QStringLiteral("org.freedesktop.portal.RemoteDesktop");
const QString kClipboard = QStringLiteral("org.freedesktop.portal.Clipboard");

constexpr uint kKeyboard = 1;
constexpr uint kUntilRevoked = 2;
constexpr int kStepMs = 5000;
// How long the person has to answer the permission dialog.
constexpr int kDialogMs = 60000;
constexpr int kIdleMs = 15000;
constexpr int kReadMs = 1000;
// The desktop reports the clipboard's owner shortly after a session starts.
constexpr int kOwnerMs = 150;

QString tokenPath() {
    return KiviPaths::dataDir() + QStringLiteral("/remote-desktop-token");
}

QString savedToken() {
    QFile file(tokenPath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.read(1024)).trimmed();
}

// Each token works once; the next session needs the one just handed out.
bool saveToken(const QString &token) {
    if (token.isEmpty()) {
        QFile::remove(tokenPath());
        return false;
    }
    KiviPaths::ensureDir(KiviPaths::dataDir());
    QSaveFile file(tokenPath());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.write(token.toUtf8());
    return file.commit();
}

bool isTextMime(const QString &mime) {
    return mime.startsWith(QLatin1String("text/plain")) || mime == QLatin1String("UTF8_STRING")
           || mime == QLatin1String("STRING") || mime == QLatin1String("TEXT");
}

QStringList stringList(const QVariant &value) {
    if (value.metaType() != QMetaType::fromType<QDBusArgument>())
        return value.toStringList();
    // GNOME's portal wraps the list in a structure.
    const auto argument = value.value<QDBusArgument>();
    QStringList list;
    if (argument.currentType() == QDBusArgument::StructureType) {
        argument.beginStructure();
        argument >> list;
        argument.endStructure();
    } else {
        argument >> list;
    }
    return list;
}

// One keyboard session, started when first needed and closed when idle.
class PortalSession : public QObject {
    Q_OBJECT
public:
    PortalSession(bool wantClipboard, uint version) : m_wantClipboard(wantClipboard), m_version(version) {
        m_idle.setSingleShot(true);
        m_idle.setInterval(kIdleMs);
        connect(&m_idle, &QTimer::timeout, this, &PortalSession::closeIfIdle);
        portal::bus().connect(QLatin1String(portal::kService), QLatin1String(portal::kPath), kClipboard,
                              QStringLiteral("SelectionOwnerChanged"), this,
                              SLOT(ownerChanged(QDBusObjectPath, QVariantMap)));
        portal::bus().connect(QLatin1String(portal::kService), QLatin1String(portal::kPath), kClipboard,
                              QStringLiteral("SelectionTransfer"), this,
                              SLOT(transfer(QDBusObjectPath, QString, uint)));
    }

    ~PortalSession() override { close(); }

    bool active() const { return !m_path.isEmpty(); }
    bool clipboardActive() const { return active() && m_clipboardEnabled; }
    bool refused() const { return m_refused; }
    QDBusObjectPath path() const { return QDBusObjectPath(m_path); }
    void askAgain() { m_refused = false; }

    // Starts a session if there is none. This is where the desktop may ask the
    // person, and a refusal is not asked about again until askAgain().
    bool ensure() {
        if (active()) {
            used();
            return true;
        }
        if (m_refused || m_starting)
            return false;
        m_starting = true;
        const bool started = start();
        m_starting = false;
        if (started)
            used();
        return started;
    }

    void used() { m_idle.start(); }

    void close() {
        m_idle.stop();
        if (!active())
            return;
        QDBusMessage message = QDBusMessage::createMethodCall(
            QLatin1String(portal::kService), m_path, QStringLiteral("org.freedesktop.portal.Session"),
            QStringLiteral("Close"));
        portal::bus().asyncCall(message);
        forget();
    }

    std::function<bool()> holdsClipboard;
    std::function<void(const QStringList &mimes, bool ours)> onOwner;
    std::function<void(const QString &mime, uint serial)> onTransfer;
    std::function<void()> onClosed;

private slots:
    void closed() {
        m_idle.stop();
        forget();
    }
    void ownerChanged(const QDBusObjectPath &session, const QVariantMap &options) {
        if (session.path() == m_path && onOwner)
            onOwner(stringList(options.value(QStringLiteral("mime_types"))),
                    options.value(QStringLiteral("session_is_owner")).toBool());
    }
    void transfer(const QDBusObjectPath &session, const QString &mime, uint serial) {
        if (session.path() == m_path && onTransfer)
            onTransfer(mime, serial);
    }

private:
    bool start() {
        const auto created = portal::call(kRemoteDesktop, QStringLiteral("CreateSession"), {},
                                          {{QStringLiteral("session_handle_token"), portal::token()}}, kStepMs);
        if (!created || !created->granted)
            return false;
        const QVariant handle = created->results.value(QStringLiteral("session_handle"));
        const QString path = handle.metaType() == QMetaType::fromType<QDBusObjectPath>()
                                 ? handle.value<QDBusObjectPath>().path()
                                 : handle.toString();
        if (path.isEmpty())
            return false;
        const QVariant object = QVariant::fromValue(QDBusObjectPath(path));

        QVariantMap devices{{QStringLiteral("types"), kKeyboard}};
        if (m_version >= 2) {
            devices.insert(QStringLiteral("persist_mode"), kUntilRevoked);
            if (const QString token = savedToken(); !token.isEmpty())
                devices.insert(QStringLiteral("restore_token"), token);
        }
        const auto selected =
            portal::call(kRemoteDesktop, QStringLiteral("SelectDevices"), {object}, devices, kStepMs);
        if (!selected || !selected->granted) {
            closePath(path);
            return false;
        }
        if (m_wantClipboard)
            portal::invoke(kClipboard, QStringLiteral("RequestClipboard"), {object, QVariantMap{}});

        m_path = path;
        portal::bus().connect(QLatin1String(portal::kService), m_path,
                              QStringLiteral("org.freedesktop.portal.Session"), QStringLiteral("Closed"), this,
                              SLOT(closed()));
        const auto started = portal::call(kRemoteDesktop, QStringLiteral("Start"), {object, QString()}, {}, kDialogMs);
        if (!started || !started->granted
            || !(started->results.value(QStringLiteral("devices")).toUInt() & kKeyboard)) {
            m_refused = true;
            close();
            return false;
        }
        m_clipboardEnabled = m_wantClipboard && started->results.value(QStringLiteral("clipboard_enabled")).toBool();
        m_restorable = saveToken(started->results.value(QStringLiteral("restore_token")).toString());
        if (m_clipboardEnabled)
            serveFor(kOwnerMs);
        return active();
    }

    static void closePath(const QString &path) {
        portal::bus().asyncCall(QDBusMessage::createMethodCall(
            QLatin1String(portal::kService), path, QStringLiteral("org.freedesktop.portal.Session"),
            QStringLiteral("Close")));
    }

    // KDE announces every session, and without a saved grant a new one would
    // ask again, so both keep theirs. Closing also drops what Kivi put on the
    // clipboard.
    void closeIfIdle() {
        if (!m_restorable || currentSession().kde() || (holdsClipboard && holdsClipboard()))
            return;
        close();
    }

    void forget() {
        if (!m_path.isEmpty())
            portal::bus().disconnect(QLatin1String(portal::kService), m_path,
                                     QStringLiteral("org.freedesktop.portal.Session"), QStringLiteral("Closed"),
                                     this, SLOT(closed()));
        m_path.clear();
        m_clipboardEnabled = false;
        if (onClosed)
            onClosed();
    }

    const bool m_wantClipboard;
    const uint m_version;
    QString m_path;
    QTimer m_idle;
    bool m_starting = false;
    bool m_refused = false;
    bool m_restorable = false;
    bool m_clipboardEnabled = false;
};

class PortalKeys : public KeySender {
public:
    PortalKeys(std::shared_ptr<PortalSession> session, WaylandConnection &connection)
        : m_session(std::move(session)), m_connection(connection) {}

    bool ready(Message *why) override {
        if (m_session->ensure())
            return true;
        refusal(why);
        return false;
    }
    bool available(Message *why) override {
        if (!m_session->refused())
            return true;
        refusal(why);
        return false;
    }
    bool paste(const std::optional<FocusedWindow> &, bool terminal) override {
        return chord(XKB_KEY_v, KEY_V, terminal);
    }
    bool copy(const FocusedWindow &, bool terminal) override { return chord(XKB_KEY_c, KEY_C, terminal); }
    bool pressReturn(const FocusedWindow &) override { return send({KEY_ENTER}); }
    void requestAccess() override {
        m_session->askAgain();
        m_session->ensure();
    }

private:
    static void refusal(Message *why) {
        if (why)
            why->source = QT_TRANSLATE_NOOP("Desktop", "Kivi isn't allowed to control the keyboard, so it can't paste.");
    }

    // Keycodes only: KWin types a keysym's letter without the held Ctrl.
    bool chord(uint32_t keysym, int usual, bool shift) {
        std::optional<int> key = portal::keycodeFor(m_connection.keymap(), keysym);
        if (!key) {
            // GNOME maps the usual key itself; KDE would type another letter.
            if (currentSession().kde())
                return false;
            key = usual;
        }
        QList<int> keys{KEY_LEFTCTRL};
        if (shift)
            keys.append(KEY_LEFTSHIFT);
        keys.append(*key);
        return send(keys);
    }

    bool notify(int key, bool pressed) {
        const QDBusMessage reply = portal::invoke(
            kRemoteDesktop, QStringLiteral("NotifyKeyboardKeycode"),
            {QVariant::fromValue(m_session->path()), QVariantMap{}, key, pressed ? 1u : 0u});
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    // Presses in order, releases in reverse. A call that failed may still have
    // arrived, so every key tried is released. No session is started here: the
    // dialog would move the focus under the keys.
    bool send(const QList<int> &keys) {
        if (!m_session->active())
            return false;
        m_session->used();
        int pressed = 0;
        bool sent = true;
        while (sent && pressed < keys.size())
            sent = notify(keys.at(pressed++), true);
        while (pressed > 0)
            sent = notify(keys.at(--pressed), false) && sent;
        return sent;
    }

    const std::shared_ptr<PortalSession> m_session;
    WaylandConnection &m_connection;
};

class PortalClipboard : public Clipboard {
public:
    explicit PortalClipboard(std::shared_ptr<PortalSession> session) : m_session(std::move(session)) {
        m_session->holdsClipboard = [this] { return m_owns; };
        m_session->onOwner = [this](const QStringList &mimes, bool ours) { ownerChanged(mimes, ours); };
        m_session->onTransfer = [this](const QString &mime, uint serial) { give(mime, serial); };
        m_session->onClosed = [this] {
            m_owns = false;
            m_offered.reset();
        };
    }

    ~PortalClipboard() override {
        m_session->holdsClipboard = nullptr;
        m_session->onOwner = nullptr;
        m_session->onTransfer = nullptr;
        m_session->onClosed = nullptr;
    }

    ClipboardContent save() override {
        ClipboardContent content;
        if (!ready())
            return content;
        if (m_owns)
            return {m_owned, true};
        // Never told what is there, so nothing may be put back over it.
        if (!m_offered)
            return content;
        content.complete = true;
        const QStringList mimes = *m_offered;
        qsizetype total = 0;
        for (const QString &mime : mimes) {
            const auto data = read(mime, kMaxFormatBytes);
            if (!data || total + data->size() > kMaxClipboardBytes) {
                content.complete = false;
                break;
            }
            total += data->size();
            content.formats.append({mime, *data});
        }
        return content;
    }

    bool own(const Formats &formats) override {
        QStringList mimes;
        for (const Format &format : formats)
            mimes.append(format.mime);
        if (!ready())
            return false;
        m_owned = formats;
        if (!select(mimes))
            return false;
        m_owns = true;
        return true;
    }

    bool clear() override {
        if (!ready())
            return false;
        m_owned.clear();
        m_owns = false;
        return select({});
    }

    bool owns() override {
        serveNow();
        return m_owns;
    }

    bool reportsRequests() const override { return true; }
    quint64 requests() const override { return m_requests; }

    std::optional<QString> text() override {
        if (!ready())
            return std::nullopt;
        if (m_owns) {
            for (const Format &format : std::as_const(m_owned)) {
                if (isTextMime(format.mime))
                    return QString::fromUtf8(format.data);
            }
            return std::nullopt;
        }
        for (const char *wanted : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "STRING", "TEXT"}) {
            if (m_offered && m_offered->contains(QLatin1String(wanted))) {
                if (const auto data = read(QLatin1String(wanted), kMaxFormatBytes))
                    return QString::fromUtf8(*data);
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    // The portal reports copies only while a session is open, and keeping one
    // open for that would show the desktop's sharing indicator all the time.
    void setWatched(bool on) override {
        if (!on)
            return;
        QMetaObject::invokeMethod(
            this,
            [this] {
                Message why;
                why.source = QT_TRANSLATE_NOOP("Desktop", "Clipboard history isn't available on this desktop.");
                emit watchFailed(why);
            },
            Qt::QueuedConnection);
    }

private:
    bool ready() { return m_session->ensure() && m_session->clipboardActive(); }

    bool select(const QStringList &mimes) {
        const QDBusMessage reply =
            portal::invoke(kClipboard, QStringLiteral("SetSelection"),
                           {QVariant::fromValue(m_session->path()),
                            QVariantMap{{QStringLiteral("mime_types"), mimes}}});
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    std::optional<QByteArray> read(const QString &mime, qsizetype limit) {
        const QDBusMessage reply = portal::invoke(kClipboard, QStringLiteral("SelectionRead"),
                                                  {QVariant::fromValue(m_session->path()), mime});
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return std::nullopt;
        const auto descriptor = reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
        const int fd = descriptor.isValid() ? fcntl(descriptor.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : -1;
        if (fd < 0)
            return std::nullopt;
        return readAndClose(fd, kReadMs, limit);
    }

    void ownerChanged(const QStringList &mimes, bool ours) {
        if (ours)
            return;
        m_owns = false;
        m_owned.clear();
        m_offered = mimes;
        // Secrets a password manager marks are left alone, as on Windows.
        if (!mimes.isEmpty() && !mimes.contains(QLatin1String("x-kde-passwordManagerHint")))
            QMetaObject::invokeMethod(this, &Clipboard::copied, Qt::QueuedConnection);
    }

    void give(const QString &mime, uint serial) {
        const QVariant session = QVariant::fromValue(m_session->path());
        std::optional<QByteArray> data;
        for (const Format &format : std::as_const(m_owned)) {
            if (format.mime == mime)
                data = format.data;
        }
        if (data) {
            const QDBusMessage reply =
                portal::invoke(kClipboard, QStringLiteral("SelectionWrite"), {session, serial});
            const auto descriptor = reply.arguments().isEmpty()
                                        ? QDBusUnixFileDescriptor()
                                        : reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
            const int fd = descriptor.isValid() ? fcntl(descriptor.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : -1;
            if (fd >= 0) {
                if (isTextMime(mime))
                    ++m_requests;
                writeAndClose(fd, *data);
            } else {
                data.reset();
            }
        }
        portal::invoke(kClipboard, QStringLiteral("SelectionWriteDone"), {session, serial, data.has_value()});
    }

    const std::shared_ptr<PortalSession> m_session;
    std::optional<QStringList> m_offered;
    Formats m_owned;
    bool m_owns = false;
    quint64 m_requests = 0;
};

} // namespace

PortalBackends makePortalBackends(WaylandConnection &connection, bool wantClipboard) {
    PortalBackends backends;
    const uint version = portal::version(kRemoteDesktop);
    if (version == 0)
        return backends;
    const bool clipboard = wantClipboard && portal::version(kClipboard) > 0;
    auto session = std::make_shared<PortalSession>(clipboard, version);
    backends.keys = std::make_unique<PortalKeys>(session, connection);
    if (clipboard)
        backends.clipboard = std::make_unique<PortalClipboard>(session);
    return backends;
}

} // namespace kivi::desktop

#include "desktop/portal/remote_desktop.moc"
