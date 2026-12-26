#include "desktop/x11/clipboard.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/snapshot.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <list>

#include <xcb/xfixes.h>

namespace kivi::desktop {

namespace {

bool isTextTarget(const QByteArray &name) {
    return name.startsWith("text/plain") || name == "UTF8_STRING" || name == "STRING" || name == "TEXT";
}

// Names the selection machinery uses for itself, not data.
bool isProtocolTarget(const QByteArray &name) {
    static const QList<QByteArray> names{"TARGETS",  "TIMESTAMP",        "MULTIPLE",     "SAVE_TARGETS",
                                         "DELETE",   "INSERT_SELECTION", "INSERT_PROPERTY"};
    return names.contains(name);
}

class X11Clipboard : public Clipboard {
public:
    explicit X11Clipboard(X11Connection &x) : m_x(x), m_window(x.createWindow()) {
        const xcb_query_extension_reply_t *fixes = xcb_get_extension_data(x.get(), &xcb_xfixes_id);
        if (fixes && fixes->present) {
            std::free(xcb_xfixes_query_version_reply(x.get(), xcb_xfixes_query_version(x.get(), 5, 0), nullptr));
            m_selectionEvent = fixes->first_event + XCB_XFIXES_SELECTION_NOTIFY;
            xcb_xfixes_select_selection_input(x.get(), m_window, x.atom("CLIPBOARD"),
                                              XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER);
        }
        x.listen(this, [this](const xcb_generic_event_t *event) { handle(event); });
        x.flush();
    }

    ~X11Clipboard() override {
        xcb_destroy_window(m_x.get(), m_window);
        m_x.flush();
    }

    ClipboardContent save() override {
        if (owns())
            return {m_owned, true};
        if (ownerOfClipboard() == XCB_WINDOW_NONE)
            return {{}, true};
        const std::optional<QStringList> targets = offeredTargets();
        if (!targets)
            return {};
        const quint64 change = m_changes;
        const ClipboardContent content = readFormats(*targets, [this](const QString &target) {
            return convert(m_x.atom(target.toUtf8()), kMaxFormatBytes);
        });
        // Formats of two different copies must not be put back as one.
        m_x.sync();
        m_x.dispatch();
        return change == m_changes ? content : ClipboardContent{};
    }

    bool own(const Formats &formats) override {
        // The wait for a timestamp also serves the news that an earlier selection
        // was lost, which must not clear the new one.
        m_since = freshTime();
        m_owned = formats;
        xcb_set_selection_owner(m_x.get(), m_window, m_x.atom("CLIPBOARD"), m_since);
        return owns();
    }

    bool clear() override {
        m_owned.clear();
        xcb_set_selection_owner(m_x.get(), XCB_WINDOW_NONE, m_x.atom("CLIPBOARD"), freshTime());
        m_x.sync();
        return true;
    }

    bool owns() override { return ownerOfClipboard() == m_window; }
    bool reportsRequests() const override { return true; }
    quint64 requests() const override { return m_requests; }

    std::optional<QString> text() override {
        if (owns()) {
            for (const Format &format : m_owned) {
                if (isTextTarget(format.mime.toUtf8()))
                    return QString::fromUtf8(format.data);
            }
            return std::nullopt;
        }
        for (const char *target : {"UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING", "TEXT"}) {
            const bool latin = qstrcmp(target, "STRING") == 0 || qstrcmp(target, "TEXT") == 0;
            if (const auto data = convert(m_x.atom(target), kMaxFormatBytes))
                return latin ? QString::fromLatin1(*data) : QString::fromUtf8(*data);
        }
        return std::nullopt;
    }

    bool markedSecret() override {
        if (owns())
            return false;
        const std::optional<QStringList> targets = offeredTargets();
        return targets && targets->contains(QLatin1String("x-kde-passwordManagerHint"));
    }

    // The selection events arrive whether or not anyone watches.
    void setWatched(bool) override {}

private:
    // A large value being handed over in pieces.
    struct Transfer {
        xcb_window_t requestor;
        xcb_atom_t property;
        xcb_atom_t type;
        QByteArray data;
        qsizetype sent = 0;
        QElapsedTimer idle;
    };

    xcb_window_t ownerOfClipboard() {
        xcb_get_selection_owner_reply_t *reply = xcb_get_selection_owner_reply(
            m_x.get(), xcb_get_selection_owner(m_x.get(), m_x.atom("CLIPBOARD")), nullptr);
        const xcb_window_t owner = reply ? reply->owner : xcb_window_t(XCB_WINDOW_NONE);
        std::free(reply);
        return owner;
    }

    // Selection ownership needs a timestamp from the server.
    xcb_timestamp_t freshTime() {
        const xcb_atom_t property = m_x.atom("KIVI_TIME");
        m_stamped = false;
        xcb_change_property(m_x.get(), XCB_PROP_MODE_APPEND, m_window, property, XCB_ATOM_INTEGER, 8, 0, nullptr);
        m_x.flush();
        const QPointer<X11Clipboard> self(this);
        waitUntil(
            [self] {
                if (!self)
                    return true;
                self->m_x.dispatch();
                return self->m_stamped;
            },
            Kivi::kTimings.desktop.clipboardRead);
        if (!self)
            return XCB_CURRENT_TIME;
        return m_x.lastTime();
    }

    std::optional<QStringList> offeredTargets() {
        const auto data = convert(m_x.atom("TARGETS"), 65536);
        if (!data)
            return std::nullopt;
        const auto *atoms = reinterpret_cast<const xcb_atom_t *>(data->constData());
        QStringList targets;
        for (qsizetype i = 0; i < data->size() / qsizetype(sizeof(xcb_atom_t)); ++i) {
            const QByteArray name = m_x.atomName(atoms[i]);
            if (!name.isEmpty() && !isProtocolTarget(name))
                targets.append(QString::fromUtf8(name));
        }
        return targets;
    }

    std::optional<QByteArray> convert(xcb_atom_t target, qsizetype limit) {
        const xcb_atom_t property = m_x.atom("KIVI_SELECTION");
        m_read = Read{};
        m_read.active = true;
        m_read.limit = limit;
        xcb_delete_property(m_x.get(), m_window, property);
        // An owner may refuse a request stamped before it took the selection.
        xcb_convert_selection(m_x.get(), m_window, m_x.atom("CLIPBOARD"), target, property, XCB_CURRENT_TIME);
        m_x.flush();
        const QPointer<X11Clipboard> self(this);
        waitUntil(
            [self] {
                if (!self)
                    return true;
                self->m_x.dispatch();
                return self->m_read.done;
            },
            Kivi::kTimings.desktop.clipboardRead);
        if (!self)
            return std::nullopt;
        m_read.active = false;
        const bool failed = !m_read.done || m_read.failed;
        const QByteArray data = m_read.data;
        if (m_probe)
            QTimer::singleShot(0, this, [this] { probeForeignCopy(); });
        if (failed)
            return std::nullopt;
        return data;
    }

    void noteForeignCopy() {
        m_probe = true;
        if (!m_read.active)
            QTimer::singleShot(0, this, [this] { probeForeignCopy(); });
    }

    void probeForeignCopy() {
        if (!m_probe || m_read.active)
            return;
        m_probe = false;
        const QPointer<X11Clipboard> self(this);
        const std::optional<QStringList> targets = offeredTargets();
        if (!self || m_probe)
            return;
        if (targets && !targets->contains(QLatin1String("x-kde-passwordManagerHint")))
            emit copied();
    }

    void handle(const xcb_generic_event_t *event) {
        const uint8_t type = event->response_type & 0x7f;
        if (m_selectionEvent && type == m_selectionEvent) {
            const auto *notify = reinterpret_cast<const xcb_xfixes_selection_notify_event_t *>(event);
            if (notify->selection == m_x.atom("CLIPBOARD"))
                ++m_changes;
            if (notify->selection == m_x.atom("CLIPBOARD") && notify->owner != m_window
                && notify->owner != XCB_WINDOW_NONE)
                noteForeignCopy();
        } else if (type == XCB_SELECTION_REQUEST) {
            serve(*reinterpret_cast<const xcb_selection_request_event_t *>(event));
        } else if (type == XCB_SELECTION_CLEAR) {
            const auto *clear = reinterpret_cast<const xcb_selection_clear_event_t *>(event);
            if (clear->owner == m_window)
                m_owned.clear();
        } else if (type == XCB_SELECTION_NOTIFY) {
            received(*reinterpret_cast<const xcb_selection_notify_event_t *>(event));
        } else if (type == XCB_PROPERTY_NOTIFY) {
            propertyChanged(*reinterpret_cast<const xcb_property_notify_event_t *>(event));
        }
    }

    void received(const xcb_selection_notify_event_t &notify) {
        if (!m_read.active || notify.requestor != m_window)
            return;
        if (notify.property == XCB_ATOM_NONE) {
            m_read.done = m_read.failed = true;
            return;
        }
        xcb_atom_t type = XCB_ATOM_NONE;
        const QByteArray value = m_x.property(m_window, notify.property, &type, true);
        m_x.flush();
        if (type == m_x.atom("INCR")) {
            m_read.incremental = true;
            return;
        }
        m_read.data = value;
        m_read.failed = value.size() > m_read.limit;
        m_read.done = true;
    }

    void propertyChanged(const xcb_property_notify_event_t &notify) {
        if (notify.window == m_window && notify.atom == m_x.atom("KIVI_TIME")) {
            m_stamped = true;
            return;
        }
        if (m_read.active && m_read.incremental && notify.window == m_window
            && notify.atom == m_x.atom("KIVI_SELECTION") && notify.state == XCB_PROPERTY_NEW_VALUE) {
            const QByteArray piece = m_x.property(m_window, notify.atom, nullptr, true);
            m_x.flush();
            m_read.data.append(piece);
            m_read.failed = m_read.data.size() > m_read.limit;
            m_read.done = piece.isEmpty() || m_read.failed;
            return;
        }
        if (notify.state != XCB_PROPERTY_DELETE)
            return;
        for (auto transfer = m_transfers.begin(); transfer != m_transfers.end(); ++transfer) {
            if (transfer->requestor != notify.window || transfer->property != notify.atom)
                continue;
            const qsizetype size = std::min<qsizetype>(chunk(), transfer->data.size() - transfer->sent);
            xcb_change_property(m_x.get(), XCB_PROP_MODE_REPLACE, transfer->requestor, transfer->property,
                                transfer->type, 8, uint32_t(size), transfer->data.constData() + transfer->sent);
            transfer->sent += size;
            transfer->idle.restart();
            if (size == 0)
                m_transfers.erase(transfer);
            m_x.flush();
            return;
        }
    }

    qsizetype chunk() const { return std::min<qsizetype>(xcb_get_maximum_request_length(m_x.get()) * 2, 1 << 20); }

    void serve(const xcb_selection_request_event_t &request) {
        if (request.owner != m_window)
            return;
        xcb_selection_notify_event_t reply{};
        reply.response_type = XCB_SELECTION_NOTIFY;
        reply.time = request.time;
        reply.requestor = request.requestor;
        reply.selection = request.selection;
        reply.target = request.target;
        reply.property = XCB_ATOM_NONE;
        const xcb_atom_t property = request.property ? request.property : request.target;

        if (request.target == m_x.atom("TARGETS")) {
            QList<xcb_atom_t> targets{m_x.atom("TARGETS"), m_x.atom("TIMESTAMP")};
            for (const Format &format : m_owned)
                targets.append(m_x.atom(format.mime.toUtf8()));
            xcb_change_property(m_x.get(), XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_ATOM, 32,
                                uint32_t(targets.size()), targets.constData());
            reply.property = property;
        } else if (request.target == m_x.atom("TIMESTAMP")) {
            xcb_change_property(m_x.get(), XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_INTEGER, 32,
                                1, &m_since);
            reply.property = property;
        } else {
            const QByteArray name = m_x.atomName(request.target);
            for (Format format : std::as_const(m_owned)) {
                if (format.mime.toUtf8() != name)
                    continue;
                if (isTextTarget(name) && fromFocusedClient(request.requestor))
                    ++m_requests;
                if (name == "STRING")
                    format.data = latin1(format.data);
                if (format.data.size() > chunk()) {
                    const int stalled = Kivi::kTimings.desktop.x11StalledTransfer;
                    m_transfers.remove_if([stalled](const Transfer &t) { return t.idle.elapsed() > stalled; });
                    m_x.select(request.requestor, XCB_EVENT_MASK_PROPERTY_CHANGE);
                    const uint32_t size = uint32_t(format.data.size());
                    xcb_change_property(m_x.get(), XCB_PROP_MODE_REPLACE, request.requestor, property,
                                        m_x.atom("INCR"), 32, 1, &size);
                    Transfer transfer{request.requestor, property, request.target, format.data, 0, {}};
                    transfer.idle.start();
                    m_transfers.push_back(transfer);
                } else {
                    xcb_change_property(m_x.get(), XCB_PROP_MODE_REPLACE, request.requestor, property,
                                        request.target, 8, uint32_t(format.data.size()), format.data.constData());
                }
                reply.property = property;
                break;
            }
        }
        xcb_send_event(m_x.get(), 0, request.requestor, XCB_EVENT_MASK_NO_EVENT,
                       reinterpret_cast<const char *>(&reply));
        m_x.flush();
    }

    // ICCCM's STRING is Latin-1. One copied from another app already is.
    QByteArray latin1(const QByteArray &string) const {
        for (const Format &format : m_owned) {
            if (format.mime == QLatin1String("UTF8_STRING") && format.data == string)
                return QString::fromUtf8(string).toLatin1();
        }
        return string;
    }

    // Clipboard managers read too, and theirs is not the paste. With no window
    // manager to say who has the focus, any reader counts.
    bool fromFocusedClient(xcb_window_t requestor) {
        const QByteArray active = m_x.property(m_x.root(), m_x.atom("_NET_ACTIVE_WINDOW"));
        if (active.size() < qsizetype(sizeof(xcb_window_t)))
            return true;
        const auto window = *reinterpret_cast<const xcb_window_t *>(active.constData());
        const uint32_t client = ~xcb_get_setup(m_x.get())->resource_id_mask;
        return window == XCB_WINDOW_NONE || (window & client) == (requestor & client);
    }

    struct Read {
        bool active = false;
        bool done = false;
        bool failed = false;
        bool incremental = false;
        qsizetype limit = 0;
        QByteArray data;
    };

    X11Connection &m_x;
    const xcb_window_t m_window;
    Formats m_owned;
    xcb_timestamp_t m_since = XCB_CURRENT_TIME;
    quint64 m_requests = 0;
    quint64 m_changes = 0;
    uint8_t m_selectionEvent = 0;
    bool m_stamped = false;
    bool m_probe = false;
    Read m_read;
    std::list<Transfer> m_transfers;
};

} // namespace

std::unique_ptr<Clipboard> makeX11Clipboard(X11Connection &connection) {
    return std::make_unique<X11Clipboard>(connection);
}

} // namespace kivi::desktop
