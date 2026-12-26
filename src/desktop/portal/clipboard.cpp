#include "desktop/portal/clipboard.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/pipe.h"
#include "desktop/portal/request.h"
#include "desktop/portal/session.h"
#include "desktop/snapshot.h"

#include <QPointer>
#include <QDBusUnixFileDescriptor>

#include <fcntl.h>

namespace kivi::desktop::portal {

namespace {

bool isTextMime(const QString &mime) {
    return mime.startsWith(QLatin1String("text/plain")) || mime == QLatin1String("UTF8_STRING")
           || mime == QLatin1String("STRING") || mime == QLatin1String("TEXT");
}

int duplicate(const QDBusMessage &reply) {
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return -1;
    const auto descriptor = reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
    return descriptor.isValid() ? fcntl(descriptor.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : -1;
}

class PortalClipboard : public Clipboard {
public:
    explicit PortalClipboard(std::shared_ptr<Session> session) : m_session(std::move(session)) {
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
        const QStringList mimes = *m_offered;
        const quint64 change = m_changes;
        content = readFormats(mimes, [this](const QString &mime) { return read(mime, kMaxFormatBytes); });
        // Formats of two different copies must not be put back as one.
        serveNow();
        return change == m_changes ? content : ClipboardContent{};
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

    bool markedSecret() override {
        return !m_owns && m_offered && m_offered->contains(QLatin1String("x-kde-passwordManagerHint"));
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
            invoke(QLatin1String(kClipboard), QStringLiteral("SetSelection"),
                           {QVariant::fromValue(m_session->path()),
                            QVariantMap{{QStringLiteral("mime_types"), mimes}}});
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    std::optional<QByteArray> read(const QString &mime, qsizetype limit) {
        const QDBusMessage reply = invoke(QLatin1String(kClipboard), QStringLiteral("SelectionRead"),
                                                  {QVariant::fromValue(m_session->path()), mime});
        const int fd = duplicate(reply);
        if (fd < 0)
            return std::nullopt;
        return readAndClose(fd, Kivi::kTimings.desktop.clipboardRead, limit);
    }

    void ownerChanged(const QStringList &mimes, bool ours) {
        if (ours)
            return;
        ++m_changes;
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
        bool sent = false;
        if (data) {
            const int fd = duplicate(
                invoke(QLatin1String(kClipboard), QStringLiteral("SelectionWrite"), {session, serial}));
            const bool text = isTextMime(mime);
            const QPointer<PortalClipboard> self(this);
            if (fd >= 0) {
                sent = writeAndCloseWithin(fd, *data, Kivi::kTimings.desktop.clipboardTransfer);
                // Only an app that got the text has pasted it.
                if (sent && text && self)
                    ++self->m_requests;
            }
        }
        // Locals only from here: the wait serves events, which may destroy this.
        invoke(QLatin1String(kClipboard), QStringLiteral("SelectionWriteDone"), {session, serial, sent});
    }

    const std::shared_ptr<Session> m_session;
    std::optional<QStringList> m_offered;
    Formats m_owned;
    bool m_owns = false;
    quint64 m_requests = 0;
    quint64 m_changes = 0;
};

} // namespace

std::unique_ptr<Clipboard> makeClipboard(std::shared_ptr<Session> session) {
    return std::make_unique<PortalClipboard>(std::move(session));
}

} // namespace kivi::desktop::portal

