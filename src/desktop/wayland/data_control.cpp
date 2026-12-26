#include "desktop/wayland/data_control.h"

#include "core/timings.h"
#include "desktop/pipe.h"
#include "desktop/snapshot.h"

#include <ext-data-control-v1-client.h>
#include <wlr-data-control-unstable-v1-client.h>

#include <QRandomGenerator>
#include <QStringList>

#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <wayland-client.h>

namespace kivi::desktop {

namespace {

struct Ext {
    using Manager = ext_data_control_manager_v1;
    using Device = ext_data_control_device_v1;
    using Source = ext_data_control_source_v1;
    using Offer = ext_data_control_offer_v1;
    using DeviceListener = ext_data_control_device_v1_listener;
    using SourceListener = ext_data_control_source_v1_listener;
    using OfferListener = ext_data_control_offer_v1_listener;
    static constexpr const wl_interface *interface = &ext_data_control_manager_v1_interface;
    static constexpr auto createSource = ext_data_control_manager_v1_create_data_source;
    static constexpr auto getDevice = ext_data_control_manager_v1_get_data_device;
    static constexpr auto destroyManager = ext_data_control_manager_v1_destroy;
    static constexpr auto listenDevice = ext_data_control_device_v1_add_listener;
    static constexpr auto setSelection = ext_data_control_device_v1_set_selection;
    static constexpr auto destroyDevice = ext_data_control_device_v1_destroy;
    static constexpr auto listenSource = ext_data_control_source_v1_add_listener;
    static constexpr auto offerMime = ext_data_control_source_v1_offer;
    static constexpr auto destroySource = ext_data_control_source_v1_destroy;
    static constexpr auto listenOffer = ext_data_control_offer_v1_add_listener;
    static constexpr auto receive = ext_data_control_offer_v1_receive;
    static constexpr auto destroyOffer = ext_data_control_offer_v1_destroy;
};

struct Wlr {
    using Manager = zwlr_data_control_manager_v1;
    using Device = zwlr_data_control_device_v1;
    using Source = zwlr_data_control_source_v1;
    using Offer = zwlr_data_control_offer_v1;
    using DeviceListener = zwlr_data_control_device_v1_listener;
    using SourceListener = zwlr_data_control_source_v1_listener;
    using OfferListener = zwlr_data_control_offer_v1_listener;
    static constexpr const wl_interface *interface = &zwlr_data_control_manager_v1_interface;
    static constexpr auto createSource = zwlr_data_control_manager_v1_create_data_source;
    static constexpr auto getDevice = zwlr_data_control_manager_v1_get_data_device;
    static constexpr auto destroyManager = zwlr_data_control_manager_v1_destroy;
    static constexpr auto listenDevice = zwlr_data_control_device_v1_add_listener;
    static constexpr auto setSelection = zwlr_data_control_device_v1_set_selection;
    static constexpr auto destroyDevice = zwlr_data_control_device_v1_destroy;
    static constexpr auto listenSource = zwlr_data_control_source_v1_add_listener;
    static constexpr auto offerMime = zwlr_data_control_source_v1_offer;
    static constexpr auto destroySource = zwlr_data_control_source_v1_destroy;
    static constexpr auto listenOffer = zwlr_data_control_offer_v1_add_listener;
    static constexpr auto receive = zwlr_data_control_offer_v1_receive;
    static constexpr auto destroyOffer = zwlr_data_control_offer_v1_destroy;
};

bool isTextMime(const QString &mime) {
    return mime.startsWith(QLatin1String("text/plain")) || mime == QLatin1String("UTF8_STRING")
           || mime == QLatin1String("STRING") || mime == QLatin1String("TEXT");
}

template <typename P>
class DataControlClipboard : public Clipboard {
public:
    DataControlClipboard(WaylandConnection &connection, typename P::Manager *manager)
        : m_connection(connection), m_manager(manager),
          m_marker(QStringLiteral("application/x-kivi-%1").arg(QRandomGenerator::global()->generate64(), 0, 16)) {
        static const typename P::DeviceListener listener = deviceListener();
        m_device = P::getDevice(m_manager, m_connection.seat());
        P::listenDevice(m_device, &listener, this);
        m_connection.roundtrip();
    }

    ~DataControlClipboard() override {
        dropSource();
        dropOffer(m_offer);
        dropOffer(m_pending);
        if (m_device)
            P::destroyDevice(m_device);
        P::destroyManager(m_manager);
        m_connection.flush();
    }

    ClipboardContent save() override {
        m_connection.roundtrip();
        if (m_source)
            return {m_owned, true};
        if (!m_offer)
            return {{}, true};
        const QStringList mimes = m_offer->mimes;
        const quint64 selection = m_selections;
        ClipboardContent content =
            readFormats(mimes, [this](const QString &mime) { return read(mime, kMaxFormatBytes); });
        // Formats of two different copies must not be put back as one.
        m_connection.roundtrip();
        return selection == m_selections ? content : ClipboardContent{};
    }

    bool own(const Formats &formats) override {
        if (!m_device)
            return false;
        static const typename P::SourceListener listener = sourceListener();
        dropSource();
        m_owned = formats;
        m_source = P::createSource(m_manager);
        P::listenSource(m_source, &listener, this);
        for (const Format &format : formats)
            P::offerMime(m_source, format.mime.toUtf8().constData());
        P::offerMime(m_source, m_marker.toUtf8().constData());
        P::setSelection(m_device, m_source);
        m_connection.roundtrip();
        return m_source != nullptr && !wl_display_get_error(m_connection.display());
    }

    bool clear() override {
        if (!m_device)
            return false;
        dropSource();
        P::setSelection(m_device, nullptr);
        m_connection.roundtrip();
        return true;
    }

    bool owns() override {
        m_connection.roundtrip();
        return m_source != nullptr;
    }

    bool reportsRequests() const override { return true; }
    quint64 requests() const override { return m_requests; }

    std::optional<QString> text() override {
        m_connection.roundtrip();
        if (m_source) {
            for (const Format &format : m_owned) {
                if (isTextMime(format.mime))
                    return QString::fromUtf8(format.data);
            }
            return std::nullopt;
        }
        if (!m_offer)
            return std::nullopt;
        for (const char *wanted : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "STRING", "TEXT"}) {
            if (!m_offer->mimes.contains(QLatin1String(wanted)))
                continue;
            const std::optional<QByteArray> data = read(QLatin1String(wanted), kMaxFormatBytes);
            if (data)
                return QString::fromUtf8(*data);
        }
        return std::nullopt;
    }

    bool markedSecret() override {
        return !m_source && m_offer && m_offer->mimes.contains(QLatin1String("x-kde-passwordManagerHint"));
    }

    // Selection events arrive whether or not anyone watches.
    void setWatched(bool) override {}

private:
    struct Offer {
        typename P::Offer *proxy = nullptr;
        QStringList mimes;
    };

    std::optional<QByteArray> read(const QString &mime, qsizetype limit) {
        int fds[2];
        if (!m_offer || pipe2(fds, O_CLOEXEC) != 0)
            return std::nullopt;
        P::receive(m_offer->proxy, mime.toUtf8().constData(), fds[1]);
        m_connection.flush();
        ::close(fds[1]);
        return readAndClose(fds[0], Kivi::kTimings.desktop.clipboardRead, limit);
    }

    void dropSource() {
        if (m_source)
            P::destroySource(m_source);
        m_source = nullptr;
        m_owned.clear();
    }

    void dropOffer(std::unique_ptr<Offer> &offer) {
        if (offer)
            P::destroyOffer(offer->proxy);
        offer.reset();
    }

    static typename P::DeviceListener deviceListener() {
        typename P::DeviceListener listener{};
        listener.data_offer = [](void *data, typename P::Device *, typename P::Offer *proxy) {
            auto *self = static_cast<DataControlClipboard *>(data);
            static const typename P::OfferListener offers{
                [](void *data, typename P::Offer *, const char *mime) {
                    static_cast<Offer *>(data)->mimes.append(QString::fromUtf8(mime));
                },
            };
            self->dropOffer(self->m_pending);
            self->m_pending = std::make_unique<Offer>();
            self->m_pending->proxy = proxy;
            P::listenOffer(proxy, &offers, self->m_pending.get());
        };
        listener.selection = [](void *data, typename P::Device *, typename P::Offer *proxy) {
            auto *self = static_cast<DataControlClipboard *>(data);
            ++self->m_selections;
            self->dropOffer(self->m_offer);
            if (!proxy || !self->m_pending || self->m_pending->proxy != proxy)
                return;
            self->m_offer = std::move(self->m_pending);
            const bool own = self->m_offer->mimes.removeAll(self->m_marker) > 0;
            // Secrets a password manager marks are left alone, as on Windows.
            if (!own && !self->m_offer->mimes.contains(QLatin1String("x-kde-passwordManagerHint")))
                QMetaObject::invokeMethod(self, &Clipboard::copied, Qt::QueuedConnection);
        };
        listener.primary_selection = [](void *data, typename P::Device *, typename P::Offer *proxy) {
            auto *self = static_cast<DataControlClipboard *>(data);
            if (proxy && self->m_pending && self->m_pending->proxy == proxy)
                self->dropOffer(self->m_pending);
        };
        listener.finished = [](void *data, typename P::Device *) {
            auto *self = static_cast<DataControlClipboard *>(data);
            P::destroyDevice(self->m_device);
            self->m_device = nullptr;
            const char *stopped =
                QT_TRANSLATE_NOOP("Desktop", "Clipboard capture stopped. Turn it off and on to retry.");
            emit self->watchFailed(Message{stopped, {}, {}});
        };
        return listener;
    }

    static typename P::SourceListener sourceListener() {
        typename P::SourceListener listener{};
        listener.send = [](void *data, typename P::Source *, const char *mime, int32_t fd) {
            auto *self = static_cast<DataControlClipboard *>(data);
            const QString wanted = QString::fromUtf8(mime);
            for (const Format &format : self->m_owned) {
                if (format.mime == wanted) {
                    if (isTextMime(wanted))
                        ++self->m_requests;
                    writeAndClose(fd, format.data);
                    return;
                }
            }
            ::close(fd);
        };
        listener.cancelled = [](void *data, typename P::Source *source) {
            auto *self = static_cast<DataControlClipboard *>(data);
            if (source == self->m_source)
                self->dropSource();
        };
        return listener;
    }

    WaylandConnection &m_connection;
    typename P::Manager *m_manager;
    typename P::Device *m_device = nullptr;
    typename P::Source *m_source = nullptr;
    std::unique_ptr<Offer> m_offer;
    std::unique_ptr<Offer> m_pending;
    Formats m_owned;
    quint64 m_requests = 0;
    quint64 m_selections = 0;
    const QString m_marker;
};

template <typename P>
std::unique_ptr<Clipboard> make(WaylandConnection &connection) {
    auto *manager = static_cast<typename P::Manager *>(connection.bind(P::interface, 2));
    if (!manager || !connection.seat())
        return nullptr;
    return std::make_unique<DataControlClipboard<P>>(connection, manager);
}

} // namespace

std::unique_ptr<Clipboard> makeDataControlClipboard(WaylandConnection &connection) {
    if (auto clipboard = make<Ext>(connection))
        return clipboard;
    return make<Wlr>(connection);
}

} // namespace kivi::desktop
