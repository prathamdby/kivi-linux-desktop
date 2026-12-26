// Clipboard backends: wl-clipboard with fakes, data-control on a private sway,
// and the X11 selection on a private Xvfb.
#include "desktop/desktop.h"
#include "desktop/paste.h"
#include "desktop/wayland/connection.h"
#include "desktop/wayland/data_control.h"
#include "desktop/wayland/wl_clipboard.h"
#include "core/timings.h"
#include "desktop/x11/clipboard.h"
#include "desktop/x11/connection.h"
#include "ipc/server.h"
#include "service/clipboard_sync.h"
#include "store/clipboard.h"
#include "store/settings_store.h"

#include "support/files.h"
#include "wlr-data-control-unstable-v1-client.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <pthread.h>
#include <poll.h>
#include <thread>
#include <unistd.h>
#include <xcb/xproto.h>
#include <wayland-client.h>

using namespace kivi::desktop;

namespace {

QByteArray missing(std::initializer_list<const char *> tools) {
    for (const char *tool : tools) {
        if (QStandardPaths::findExecutable(QString::fromLatin1(tool)).isEmpty())
            return tool;
    }
    return {};
}

void skipIfMissing(const QByteArray &tool) {
    if (tool.isEmpty())
        return;
    const QByteArray why = "missing " + tool;
    if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
        QFAIL(why.constData());
    QSKIP(why.constData());
}

void isolate() {
    qunsetenv("WAYLAND_DISPLAY");
    qunsetenv("DISPLAY");
    qunsetenv("SWAYSOCK");
    qunsetenv("DBUS_SESSION_BUS_ADDRESS");
}

class PrivateDisplay {
public:
    QTemporaryDir dir;
    QProcess process;
    QByteArray wayland;
    QByteArray x11;

    bool startSway() {
        isolate();
        if (!dir.isValid())
            return false;
        QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        qputenv("HOME", dir.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("config")).toUtf8());
        qputenv("WLR_BACKENDS", "headless");
        qputenv("WLR_RENDERER", "pixman");
        qputenv("WLR_LIBINPUT_NO_DEVICES", "1");
        process.setStandardErrorFile(dir.filePath(QStringLiteral("sway.err")));
        process.start(QStringLiteral("sway"), {QStringLiteral("-c"), QStringLiteral("/dev/null")});
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 15000) {
            const QDir folder(dir.path());
            const QStringList sockets = folder.entryList({QStringLiteral("wayland-?")}, QDir::System);
            const QStringList ipc = folder.entryList({QStringLiteral("sway-ipc.*.sock")}, QDir::System);
            if (!sockets.isEmpty() && !ipc.isEmpty()) {
                wayland = sockets.first().toUtf8();
                qputenv("WAYLAND_DISPLAY", wayland);
                qputenv("SWAYSOCK", folder.filePath(ipc.first()).toUtf8());
                return true;
            }
            if (process.state() == QProcess::NotRunning)
                return false;
            QTest::qWait(50);
        }
        return false;
    }

    bool startXvfb() {
        isolate();
        if (!dir.isValid())
            return false;
        qputenv("HOME", dir.path().toUtf8());
        for (int number = 40; number < 80; ++number) {
            if (QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number)))
                continue;
            x11 = QByteArray(":") + QByteArray::number(number);
            process.start(QStringLiteral("Xvfb"), {QString::fromUtf8(x11), QStringLiteral("-screen"),
                                                   QStringLiteral("0"), QStringLiteral("1280x720x24"),
                                                   QStringLiteral("-nolisten"), QStringLiteral("tcp"),
                                                   QStringLiteral("-noreset")});
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < 8000) {
                if (QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number))) {
                    qputenv("DISPLAY", x11);
                    return true;
                }
                if (process.state() == QProcess::NotRunning)
                    break;
                QTest::qWait(30);
            }
        }
        return false;
    }

    void stop() {
        process.terminate();
        if (process.state() != QProcess::NotRunning && !process.waitForFinished(3000))
            process.kill();
    }

    QByteArray swayError() const {
        QFile file(dir.filePath(QStringLiteral("sway.err")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
};

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool sameBytes(const Formats &formats, const QString &mime, const QByteArray &data) {
    for (const Format &format : formats) {
        if (format.mime == mime)
            return format.data == data;
    }
    return false;
}

// Another client's clipboard offer, served on its own thread.
class ForeignOffer {
public:
    struct Item {
        QByteArray mime;
        QByteArray data;
        bool answer = true;
    };

    QList<Item> items;
    bool password = false;
    std::atomic<bool> ready{false};
    std::atomic<int> sends{0};

    bool start() {
        thread = std::thread([this] { run(); });
        QElapsedTimer clock;
        clock.start();
        while (!ready && clock.elapsed() < 3000)
            QTest::qWait(10);
        return ready;
    }

    ~ForeignOffer() {
        stop = true;
        if (thread.joinable())
            thread.join();
    }

private:
    void run() {
        sigset_t pipeSignal;
        sigemptyset(&pipeSignal);
        sigaddset(&pipeSignal, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipeSignal, nullptr);
        wl_display *display = wl_display_connect(nullptr);
        if (!display) {
            ready = true;
            failed = true;
            return;
        }
        static const wl_registry_listener registryListener{
            [](void *data, wl_registry *, uint32_t name, const char *interface, uint32_t version) {
                auto *self = static_cast<ForeignOffer *>(data);
                if (qstrcmp(interface, zwlr_data_control_manager_v1_interface.name) == 0) {
                    self->managerName = name;
                    self->managerVersion = version;
                } else if (qstrcmp(interface, wl_seat_interface.name) == 0) {
                    self->seatName = name;
                }
            },
            [](void *, wl_registry *, uint32_t) {},
        };
        wl_registry *registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &registryListener, this);
        wl_display_roundtrip(display);
        if (!managerName || !seatName) {
            wl_display_disconnect(display);
            failed = true;
            ready = true;
            return;
        }
        auto *manager = static_cast<zwlr_data_control_manager_v1 *>(
            wl_registry_bind(registry, managerName, &zwlr_data_control_manager_v1_interface,
                             qMin(managerVersion, 2u)));
        auto *seat = static_cast<wl_seat *>(wl_registry_bind(registry, seatName, &wl_seat_interface, 1));
        auto *device = zwlr_data_control_manager_v1_get_data_device(manager, seat);
        auto *source = zwlr_data_control_manager_v1_create_data_source(manager);
        static const zwlr_data_control_source_v1_listener sourceListener{
            [](void *data, zwlr_data_control_source_v1 *, const char *mime, int32_t fd) {
                auto *self = static_cast<ForeignOffer *>(data);
                ++self->sends;
                for (const Item &item : self->items) {
                    if (item.mime != mime)
                        continue;
                    if (item.answer) {
                        qsizetype sent = 0;
                        while (sent < item.data.size()) {
                            const ssize_t wrote =
                                ::write(fd, item.data.constData() + sent, size_t(item.data.size() - sent));
                            if (wrote < 0 && errno == EINTR)
                                continue;
                            if (wrote <= 0)
                                break;
                            sent += wrote;
                        }
                        ::close(fd);
                    } else {
                        self->held.append(fd);
                    }
                    return;
                }
                ::close(fd);
            },
            [](void *, zwlr_data_control_source_v1 *) {},
        };
        zwlr_data_control_source_v1_add_listener(source, &sourceListener, this);
        for (const Item &item : items)
            zwlr_data_control_source_v1_offer(source, item.mime.constData());
        if (password)
            zwlr_data_control_source_v1_offer(source, "x-kde-passwordManagerHint");
        zwlr_data_control_device_v1_set_selection(device, source);
        wl_display_roundtrip(display);
        ready = true;
        while (!stop) {
            pollfd waiting{wl_display_get_fd(display), POLLIN, 0};
            wl_display_flush(display);
            if (wl_display_prepare_read(display) != 0) {
                wl_display_dispatch_pending(display);
                continue;
            }
            if (poll(&waiting, 1, 40) > 0)
                wl_display_read_events(display);
            else
                wl_display_cancel_read(display);
            wl_display_dispatch_pending(display);
        }
        for (int fd : held)
            ::close(fd);
        zwlr_data_control_source_v1_destroy(source);
        zwlr_data_control_device_v1_destroy(device);
        zwlr_data_control_manager_v1_destroy(manager);
        wl_seat_destroy(seat);
        wl_registry_destroy(registry);
        wl_display_disconnect(display);
    }

    std::thread thread;
    std::atomic<bool> stop{false};
    uint32_t managerName = 0;
    uint32_t seatName = 0;
    uint32_t managerVersion = 0;
    bool failed = false;
    QList<int> held;
};

class X11Peer {
public:
    QList<QPair<QByteArray, QByteArray>> formats;
    bool silent = false;
    bool password = false;
    bool mindsTime = false; // refuses a request stamped before it took the selection
    std::atomic<bool> ready{false};
    QByteArray readBack;
    std::atomic<bool> readDone{false};

    bool start() {
        thread = std::thread([this] { run(); });
        QElapsedTimer clock;
        clock.start();
        while (!ready && clock.elapsed() < 3000)
            QTest::qWait(10);
        return ready && !failed;
    }

    xcb_window_t id() const { return window; }

    void request(const QByteArray &mime) {
        wanted = mime;
        readDone = false;
        readBack.clear();
        asking = true;
    }

    ~X11Peer() {
        stop = true;
        if (thread.joinable())
            thread.join();
    }

private:
    xcb_atom_t intern(xcb_connection_t *connection, const QByteArray &name) {
        xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
            connection, xcb_intern_atom(connection, 0, uint16_t(name.size()), name.constData()), nullptr);
        const xcb_atom_t atom = reply ? reply->atom : xcb_atom_t(XCB_ATOM_NONE);
        std::free(reply);
        return atom;
    }

    // The server stamps the event that a change to our own window raises.
    xcb_timestamp_t serverTime(xcb_connection_t *connection) {
        xcb_change_property(connection, XCB_PROP_MODE_APPEND, window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, 0,
                            nullptr);
        xcb_flush(connection);
        while (xcb_generic_event_t *event = xcb_wait_for_event(connection)) {
            const bool stamped = (event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY;
            const xcb_timestamp_t time =
                stamped ? reinterpret_cast<xcb_property_notify_event_t *>(event)->time : XCB_CURRENT_TIME;
            std::free(event);
            if (stamped)
                return time;
        }
        return XCB_CURRENT_TIME;
    }

    void reply(xcb_connection_t *connection, const xcb_selection_request_event_t &request, xcb_atom_t property) {
        xcb_selection_notify_event_t notify{};
        notify.response_type = XCB_SELECTION_NOTIFY;
        notify.time = request.time;
        notify.requestor = request.requestor;
        notify.selection = request.selection;
        notify.target = request.target;
        notify.property = property;
        xcb_send_event(connection, 0, request.requestor, XCB_EVENT_MASK_NO_EVENT,
                       reinterpret_cast<const char *>(&notify));
        xcb_flush(connection);
    }

    void run() {
        int screenNumber = 0;
        xcb_connection_t *connection = xcb_connect(nullptr, &screenNumber);
        if (xcb_connection_has_error(connection)) {
            xcb_disconnect(connection);
            failed = true;
            ready = true;
            return;
        }
        xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(connection));
        window = xcb_generate_id(connection);
        const uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screens.data->root, -1, -1, 1, 1, 0,
                          XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &mask);
        const xcb_atom_t clipboard = intern(connection, "CLIPBOARD");
        const xcb_atom_t targets = intern(connection, "TARGETS");
        const xcb_atom_t incr = intern(connection, "INCR");
        const xcb_timestamp_t since = serverTime(connection);
        xcb_set_selection_owner(connection, window, clipboard, since);
        xcb_flush(connection);
        ready = true;

        struct Chunk {
            xcb_window_t requestor = 0;
            xcb_atom_t property = 0;
            QByteArray data;
            qsizetype sent = 0;
        };
        QList<Chunk> chunks;
        while (!stop) {
            if (asking.exchange(false)) {
                xcb_convert_selection(connection, window, clipboard, intern(connection, wanted),
                                      intern(connection, "PEER_OUT"), XCB_CURRENT_TIME);
                xcb_flush(connection);
            }
            xcb_generic_event_t *event = xcb_poll_for_event(connection);
            if (!event) {
                pollfd waiting{xcb_get_file_descriptor(connection), POLLIN, 0};
                poll(&waiting, 1, 30);
                continue;
            }
            const uint8_t type = event->response_type & 0x7f;
            if (type == XCB_SELECTION_REQUEST && !silent) {
                const auto &request = *reinterpret_cast<xcb_selection_request_event_t *>(event);
                const xcb_atom_t property = request.property ? request.property : request.target;
                if (mindsTime && request.time != XCB_CURRENT_TIME && request.time < since) {
                    reply(connection, request, XCB_ATOM_NONE);
                } else if (request.target == targets) {
                    QList<xcb_atom_t> atoms{targets};
                    for (const auto &format : formats)
                        atoms.append(intern(connection, format.first));
                    if (password)
                        atoms.append(intern(connection, "x-kde-passwordManagerHint"));
                    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_ATOM,
                                        32, uint32_t(atoms.size()), atoms.constData());
                    reply(connection, request, property);
                } else {
                    const QByteArray name = [&] {
                        xcb_get_atom_name_reply_t *named = xcb_get_atom_name_reply(
                            connection, xcb_get_atom_name(connection, request.target), nullptr);
                        QByteArray out;
                        if (named) {
                            out = QByteArray(xcb_get_atom_name_name(named), xcb_get_atom_name_name_length(named));
                            std::free(named);
                        }
                        return out;
                    }();
                    bool served = false;
                    for (const auto &format : formats) {
                        if (format.first != name)
                            continue;
                        if (format.second.size() > (1 << 20)) {
                            const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
                            xcb_change_window_attributes(connection, request.requestor, XCB_CW_EVENT_MASK, &events);
                            const uint32_t size = uint32_t(format.second.size());
                            xcb_change_property(connection, XCB_PROP_MODE_REPLACE, request.requestor, property, incr,
                                                32, 1, &size);
                            chunks.append({request.requestor, property, format.second, 0});
                        } else {
                            xcb_change_property(connection, XCB_PROP_MODE_REPLACE, request.requestor, property,
                                                request.target, 8, uint32_t(format.second.size()),
                                                format.second.constData());
                        }
                        reply(connection, request, property);
                        served = true;
                        break;
                    }
                    if (!served)
                        reply(connection, request, XCB_ATOM_NONE);
                }
            } else if (type == XCB_PROPERTY_NOTIFY) {
                const auto &notify = *reinterpret_cast<xcb_property_notify_event_t *>(event);
                if (notify.state == XCB_PROPERTY_DELETE) {
                    for (int i = 0; i < chunks.size(); ++i) {
                        if (chunks[i].requestor != notify.window || chunks[i].property != notify.atom)
                            continue;
                        const qsizetype size = qMin<qsizetype>(1 << 18, chunks[i].data.size() - chunks[i].sent);
                        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, chunks[i].requestor, chunks[i].property,
                                            intern(connection, "UTF8_STRING"), 8, uint32_t(size),
                                            chunks[i].data.constData() + chunks[i].sent);
                        chunks[i].sent += size;
                        if (size == 0)
                            chunks.removeAt(i);
                        xcb_flush(connection);
                        break;
                    }
                } else if (notify.window == window && notify.atom == intern(connection, "PEER_OUT")
                           && notify.state == XCB_PROPERTY_NEW_VALUE) {
                    xcb_get_property_reply_t *property = xcb_get_property_reply(
                        connection,
                        xcb_get_property(connection, 1, window, notify.atom, XCB_GET_PROPERTY_TYPE_ANY, 0, 1 << 18),
                        nullptr);
                    if (property) {
                        const int length = xcb_get_property_value_length(property);
                        readBack.append(static_cast<const char *>(xcb_get_property_value(property)), length);
                        std::free(property);
                        if (length == 0)
                            readDone = true;
                    }
                }
            } else if (type == XCB_SELECTION_NOTIFY) {
                const auto &notify = *reinterpret_cast<xcb_selection_notify_event_t *>(event);
                if (notify.requestor == window) {
                    if (notify.property == XCB_ATOM_NONE) {
                        readDone = true;
                    } else {
                        xcb_get_property_reply_t *property = xcb_get_property_reply(
                            connection,
                            xcb_get_property(connection, 1, window, notify.property, XCB_GET_PROPERTY_TYPE_ANY, 0,
                                             1 << 18),
                            nullptr);
                        if (property) {
                            if (property->type == incr) {
                                std::free(property);
                            } else {
                                readBack.append(static_cast<const char *>(xcb_get_property_value(property)),
                                                xcb_get_property_value_length(property));
                                std::free(property);
                                readDone = true;
                            }
                        }
                    }
                }
            }
            std::free(event);
        }
        xcb_disconnect(connection);
    }

    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<bool> asking{false};
    bool failed = false;
    xcb_window_t window = 0;
    QByteArray wanted;
};

FocusedWindow chatWindow() {
    FocusedWindow out;
    out.appId = QStringLiteral("firefox");
    out.title = QStringLiteral("Chat");
    out.id = QStringLiteral("0xabc");
    out.pid = 4242;
    return out;
}

class SteadyWindow : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return chatWindow(); }
    Identity identity() const override { return Identity::Full; }
};

class ReadyKeys : public KeySender {
public:
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool) override { return false; }
    bool copy(const FocusedWindow &, bool) override { return false; }
    bool pressReturn(const FocusedWindow &) override { return true; }
};

class ClearReader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        return Kivi::SensitiveFocus::Clear;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }
};

// Held until the test lets go, so a delivery sits in waitForKeys and queues copies.
class HeldGate : public Hotkeys {
public:
    HeldGate(std::atomic<bool> &release, std::atomic<bool> &inside) : m_release(release), m_inside(inside) {}
    bool held() const override {
        m_inside.store(true);
        return !m_release.load();
    }
    DesktopStatus status() const override { return {}; }

    std::atomic<bool> &m_release;
    std::atomic<bool> &m_inside;
};

class SignedIn : public AccountPort {
public:
    std::optional<AccountScope> scope() const override {
        return AccountScope{QStringLiteral("user-1"), {}, {}};
    }
    void bearer(QObject *, BearerCallback) override {}
    void refreshBearer(QObject *, BearerCallback) override {}
    void get(const QString &, QObject *, ApiCallback) override {}
    void post(const QString &, const QJsonObject &, QObject *, ApiCallback) override {}
    void usageChanged() override {}
};

QStringList historyText(const Kivi::ClipboardHistory &history) {
    QStringList texts;
    for (const QVariant &row : history.rows())
        texts.append(row.toMap().value(QStringLiteral("text")).toString());
    return texts;
}

} // namespace

class WlClipboardTests : public QObject {
    Q_OBJECT

private slots:
    void roundTripUsesOneFormat() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString store = dir.filePath(QStringLiteral("store"));
        const QString log = dir.filePath(QStringLiteral("copy.log"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-copy"),
            "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + log.toUtf8() + "'\n"
            "if [ \"$1\" = \"--clear\" ]; then : > '" + store.toUtf8() + "'; exit 0; fi\n"
            "cat > '" + store.toUtf8() + "'\nexit 0\n"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\n"
            "if [ \"$1\" = \"--list-types\" ]; then echo text/plain; echo image/png; exit 0; fi\n"
            "cat '" + store.toUtf8() + "'\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());

        auto clipboard = makeWlClipboard();
        QVERIFY(clipboard);
        QVERIFY(!clipboard->reportsRequests());
        QCOMPARE(clipboard->requests(), 0u);

        Formats formats{{QStringLiteral("text/plain"), QByteArray("words")},
                        {QStringLiteral("image/png"), QByteArray("\x89PNG", 4)}};
        QVERIFY(clipboard->own(formats));
        QFile copied(log);
        QVERIFY(copied.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(copied.readAll()).contains(QStringLiteral("--type image/png")));
        QVERIFY(clipboard->owns());

        QVERIFY(support::write(store, "other"));
        QVERIFY(!clipboard->owns());
        QVERIFY(clipboard->clear());
        QVERIFY(!clipboard->owns());
    }

    void listTypesFailureIsIncomplete() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-paste"),
                                          "#!/bin/bash\nif [ \"$1\" = \"--list-types\" ]; then exit 1; fi\nexit 1\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\ncat >/dev/null\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        auto clipboard = makeWlClipboard();
        const ClipboardContent saved = clipboard->save();
        QVERIFY(!saved.complete);
        QVERIFY(saved.formats.isEmpty());
    }

    void emptyClipboardCanBePutBack() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\nif [ \"$1\" = \"--list-types\" ]; then exit 0; fi\nexit 1\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        const ClipboardContent saved = makeWlClipboard()->save();
        QVERIFY(saved.complete);
        QVERIFY(saved.formats.isEmpty());
    }

    void unreadTypeMakesTheSnapshotIncomplete() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\n"
            "if [ \"$1\" = \"--list-types\" ]; then echo text/plain; echo image/png; exit 0; fi\n"
            "case \"$*\" in *image/png*) sleep 3 ;; esac\nprintf words\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        const ClipboardContent saved = makeWlClipboard()->save();
        QVERIFY(!saved.complete);
        // The format that could be read is still worth putting back.
        QCOMPARE(saved.formats, (Formats{{QStringLiteral("text/plain"), QByteArray("words")}}));
    }

    void oversizedFormatIsNotRestorable() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\n"
            "if [ \"$1\" = \"--list-types\" ]; then echo text/plain; exit 0; fi\n"
            "dd if=/dev/zero bs=1048576 count=49 status=none\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        QVERIFY(!makeWlClipboard()->save().complete);
    }

    void watchStartsTheHelper() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString log = dir.filePath(QStringLiteral("watch.log"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + log.toUtf8() + "'\n"
            "case \"$*\" in *--watch*) sleep 30 ;; esac\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        auto clipboard = makeWlClipboard();
        clipboard->setWatched(true);
        QTRY_VERIFY_WITH_TIMEOUT(readFile(log).contains("--watch"), 2000);
        clipboard->setWatched(false);
        clipboard->setWatched(false);
    }

    void nextCopySeesAChange() {
        QTemporaryDir dir;
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString store = dir.filePath(QStringLiteral("store"));
        QVERIFY(support::write(store, "before"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\nif [ \"$1\" = \"--list-types\" ]; then echo text/plain; exit 0; fi\ncat '" + store.toUtf8()
                + "'\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wl-copy"), "#!/bin/bash\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());
        auto clipboard = makeWlClipboard();
        const auto copied = clipboard->nextCopy();
        QTimer::singleShot(60, [&] { support::write(store, "after"); });
        QVERIFY(copied(800));
        QCOMPARE(clipboard->text(), QStringLiteral("after"));
    }
};

class DataControlTests : public QObject {
    Q_OBJECT

    PrivateDisplay session;

private slots:
    void initTestCase() {
        skipIfMissing(missing({"sway", "wl-copy", "wl-paste"}));
        QVERIFY2(session.startSway(), session.swayError().constData());
    }

    void cleanupTestCase() { session.stop(); }

    void severalFormatsRoundTrip() {
        ForeignOffer offer;
        const QByteArray text = QByteArray("héllo");
        const QByteArray html = QByteArray("<b>old</b>");
        const QByteArray image = QByteArray("\x89PNG\r\n", 6);
        offer.items = {{"text/plain", text}, {"text/html", html}, {"image/png", image}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        QVERIFY(connection);
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(clipboard);
        QVERIFY(clipboard->reportsRequests());
        const ClipboardContent saved = clipboard->save();
        QVERIFY(saved.complete);
        QVERIFY(sameBytes(saved.formats, QStringLiteral("text/plain"), text));
        QVERIFY(sameBytes(saved.formats, QStringLiteral("text/html"), html));
        QVERIFY(sameBytes(saved.formats, QStringLiteral("image/png"), image));
        QCOMPARE(clipboard->text(), QString::fromUtf8(text));
    }

    void requestsCountOnlyATextRead() {
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(clipboard->own({{QStringLiteral("image/png"), QByteArray("png")},
                                {QStringLiteral("text/plain"), QByteArray("words")}}));
        QCOMPARE(clipboard->requests(), 0u);
        QProcess paste;
        paste.start(QStringLiteral("wl-paste"), {QStringLiteral("--type"), QStringLiteral("image/png"),
                                                  QStringLiteral("--no-newline")});
        QTRY_COMPARE_WITH_TIMEOUT(paste.state(), QProcess::NotRunning, 2000);
        QCOMPARE(clipboard->requests(), 0u);
        paste.start(QStringLiteral("wl-paste"), {QStringLiteral("--no-newline")});
        QTRY_COMPARE_WITH_TIMEOUT(paste.state(), QProcess::NotRunning, 2000);
        QCOMPARE(paste.readAllStandardOutput(), QByteArray("words"));
        QVERIFY(clipboard->requests() >= 1);
    }

    void ownsUntilAnotherCopy() {
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        QVERIFY(clipboard->owns());
        QSignalSpy copied(clipboard.get(), &Clipboard::copied);
        QProcess writer;
        writer.start(QStringLiteral("wl-copy"), {QStringLiteral("--foreground")});
        QVERIFY(writer.waitForStarted());
        writer.write("theirs");
        writer.closeWriteChannel();
        QTRY_VERIFY_WITH_TIMEOUT(copied.count() > 0, 2000);
        QVERIFY(!clipboard->owns());
        QCOMPARE(clipboard->text(), QStringLiteral("theirs"));
        writer.kill();
        writer.waitForFinished(1000);
    }

    void passwordHintIsNotAnnounced() {
        ForeignOffer offer;
        offer.password = true;
        offer.items = {{"text/plain", "secret"}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QSignalSpy copied(clipboard.get(), &Clipboard::copied);
        QTest::qWait(200);
        QCOMPARE(copied.count(), 0);
        QCOMPARE(clipboard->text(), QStringLiteral("secret"));
    }

    void emptyClipboard() {
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(clipboard->clear());
        const ClipboardContent saved = clipboard->save();
        QVERIFY(saved.complete);
        QVERIFY(saved.formats.isEmpty());
        QVERIFY(!clipboard->text());
    }

    void megabyteRoundTrip() {
        const QByteArray payload(2 * 1024 * 1024, 'M');
        ForeignOffer offer;
        offer.items = {{"text/plain", payload}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        const ClipboardContent saved = clipboard->save();
        QVERIFY(saved.complete);
        QVERIFY(sameBytes(saved.formats, QStringLiteral("text/plain"), payload));
    }

    void formatOverTheCapIsIncomplete() {
        ForeignOffer offer;
        offer.items = {{"text/plain", QByteArray(kMaxFormatBytes + 1, 'Z')}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(!clipboard->save().complete);
    }

    void totalOverTheCapIsIncomplete() {
        const QByteArray half(40 * 1024 * 1024, 'A');
        ForeignOffer offer;
        offer.items = {{"text/plain", half}, {"application/octet-stream", half}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(!clipboard->save().complete);
    }

    void silentSourceIsIncomplete() {
        ForeignOffer offer;
        offer.items = {{"text/plain", "never", false}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(!clipboard->save().complete);
    }

    void textFallsBackWhenAMimeDoesNotAnswer() {
        ForeignOffer offer;
        offer.items = {{"UTF8_STRING", "held", false}, {"text/plain", "ready"}};
        QVERIFY(offer.start());
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        QCOMPARE(clipboard->text(), QStringLiteral("ready"));
    }

    void queuedCopyRecordsALaterPassword() {
        std::atomic<int> announced{0};
        std::atomic<int> turns{0};
        std::atomic<bool> releaseHold{false};
        std::atomic<bool> inHold{false};
        Clipboard *live = nullptr;
        auto desktop = Desktop::create([&] {
            Backends parts;
            parts.wayland = WaylandConnection::open();
            if (!parts.wayland)
                return parts;
            parts.clipboard = makeDataControlClipboard(*parts.wayland);
            live = parts.clipboard.get();
            QObject::connect(parts.clipboard.get(), &Clipboard::copied, parts.clipboard.get(),
                             [&] { announced.fetch_add(1); }, Qt::DirectConnection);
            auto *timer = new QTimer(parts.clipboard.get());
            timer->setInterval(5);
            QObject::connect(timer, &QTimer::timeout, parts.clipboard.get(), [&] { turns.fetch_add(1); });
            timer->start();
            parts.windows = std::make_unique<SteadyWindow>();
            parts.keys = std::make_unique<ReadyKeys>();
            parts.reader = std::make_unique<ClearReader>();
            parts.hotkeys = std::make_unique<HeldGate>(releaseHold, inHold);
            return parts;
        });
        QVERIFY(live);

        QTemporaryDir store;
        QVERIFY(store.isValid());
        SettingsStore settings;
        settings.apply({{QStringLiteral("clipboardHistory"), true}});
        Kivi::ClipboardHistory history(store.filePath(QStringLiteral("history.json")));
        SignedIn account;
        kivi::ipc::Server server;
        kivi::service::ClipboardSync sync(history, settings, account, *desktop, server);
        sync.sync();
        std::atomic<bool> watching{false};
        desktop->focusedWindow(this, [&](const std::optional<FocusedWindow> &) { watching.store(true); });
        QTRY_VERIFY(watching.load());

        const QString secret = QStringLiteral("hinted-secret-9f3a");
        Delivery delivery;
        delivery.pressReturn = true;
        delivery.target = chatWindow();
        std::atomic<bool> finished{false};
        desktop->deliver(delivery, [&](const DeliveryResult &) { finished.store(true); });
        QTRY_VERIFY(inHold.load());

        ForeignOffer plain;
        plain.items = {{"text/plain", "plain-copy"}};
        QVERIFY(plain.start());
        QTRY_VERIFY_WITH_TIMEOUT(announced.load() >= 1, 5000);

        const int seen = turns.load();
        ForeignOffer hidden;
        hidden.password = true;
        hidden.items = {{"text/plain", secret.toUtf8()}};
        QVERIFY(hidden.start());
        QTRY_VERIFY_WITH_TIMEOUT(turns.load() > seen + 1, 5000);
        QCOMPARE(announced.load(), 1);

        releaseHold.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(finished.load(), 5000);
        const QStringList stored = historyText(history);
        QVERIFY2(stored.isEmpty(), qPrintable(QStringLiteral("history stored: ") + stored.join(QStringLiteral(", "))));
    }
};

class X11ClipboardTests : public QObject {
    Q_OBJECT

    PrivateDisplay session;

private slots:
    void initTestCase() {
        skipIfMissing(missing({"Xvfb"}));
        QVERIFY(session.startXvfb());
    }

    void cleanupTestCase() { session.stop(); }

    void severalFormatsRoundTrip() {
        X11Peer peer;
        const QByteArray text("héllo");
        const QByteArray html("<b>old</b>");
        const QByteArray image("\x89PNG\r\n", 6);
        peer.formats = {{"text/plain", text}, {"text/html", html}, {"image/png", image}};
        QVERIFY(peer.start());
        auto connection = X11Connection::open();
        QVERIFY(connection);
        auto clipboard = makeX11Clipboard(*connection);
        const ClipboardContent saved = clipboard->save();
        QVERIFY(saved.complete);
        QVERIFY(sameBytes(saved.formats, QStringLiteral("text/plain"), text));
        QVERIFY(sameBytes(saved.formats, QStringLiteral("text/html"), html));
        QVERIFY(sameBytes(saved.formats, QStringLiteral("image/png"), image));
    }

    void incrOverOneMegabyte() {
        const QByteArray payload(2 * 1024 * 1024, 'I');
        X11Peer peer;
        peer.formats = {{"UTF8_STRING", payload}};
        QVERIFY(peer.start());
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        const ClipboardContent saved = clipboard->save();
        QVERIFY2(saved.complete, "INCR receive did not finish");
        QVERIFY(sameBytes(saved.formats, QStringLiteral("UTF8_STRING"), payload));

        QVERIFY(clipboard->own({{QStringLiteral("UTF8_STRING"), payload}}));
        auto readerConnection = X11Connection::open();
        auto reader = makeX11Clipboard(*readerConnection);
        const ClipboardContent served = reader->save();
        QVERIFY2(served.complete, "INCR send did not finish");
        QVERIFY(sameBytes(served.formats, QStringLiteral("UTF8_STRING"), payload));
    }

    void emptyAndOwned() {
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QVERIFY(clipboard->clear());
        const ClipboardContent empty = clipboard->save();
        QVERIFY(empty.complete);
        QVERIFY(empty.formats.isEmpty());

        QSignalSpy copied(clipboard.get(), &Clipboard::copied);
        X11Peer peer;
        peer.formats = {{"UTF8_STRING", "theirs"}};
        QVERIFY(peer.start());
        QTRY_VERIFY_WITH_TIMEOUT(copied.count() > 0, 2000);
        QCOMPARE(clipboard->text(), QStringLiteral("theirs"));
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        QVERIFY(clipboard->owns());
        QCOMPARE(clipboard->requests(), 0u);
    }

    void textIgnoresAPlainTextTarget() {
        // X11 text() asks for UTF8_STRING and STRING, not text/plain.
        X11Peer peer;
        peer.formats = {{"text/plain", "héllo"}};
        QVERIFY(peer.start());
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QCOMPARE(clipboard->text(), QStringLiteral("héllo"));
    }

    void silentSourceIsIncomplete() {
        X11Peer peer;
        peer.silent = true;
        peer.formats = {{"text/plain", "hidden"}};
        QVERIFY(peer.start());
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QVERIFY(!clipboard->save().complete);
    }

    void formatOverTheCapIsIncomplete() {
        X11Peer peer;
        peer.formats = {{"text/plain", QByteArray(kMaxFormatBytes + 1, 'Z')}};
        QVERIFY(peer.start());
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QVERIFY(!clipboard->save().complete);
    }

    void silentOwnerIsNotAnnounced() {
        auto connection = X11Connection::open();
        QVERIFY(connection);
        auto clipboard = makeX11Clipboard(*connection);
        QSignalSpy copied(clipboard.get(), &Clipboard::copied);
        X11Peer peer;
        peer.silent = true;
        peer.formats = {{"UTF8_STRING", "hidden"}};
        QVERIFY(peer.start());
        QVERIFY(!copied.wait(Kivi::kTimings.desktop.clipboardTransfer));
        QCOMPARE(copied.count(), 0);
    }

    void passwordHintIsNotAnnounced() {
        auto connection = X11Connection::open();
        QVERIFY(connection);
        auto clipboard = makeX11Clipboard(*connection);
        QSignalSpy copied(clipboard.get(), &Clipboard::copied);
        X11Peer peer;
        peer.password = true;
        peer.formats = {{"UTF8_STRING", "secret"}};
        QVERIFY(peer.start());
        QVERIFY(!copied.wait(Kivi::kTimings.desktop.clipboardRead));
        QCOMPARE(copied.count(), 0);
        QCOMPARE(clipboard->text(), QStringLiteral("secret"));
    }

    void aCopyMadeAfterKivisLastEventIsReadable() {
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        QTest::qWait(50);
        X11Peer peer;
        peer.mindsTime = true;
        peer.formats = {{"UTF8_STRING", "theirs"}};
        QVERIFY(peer.start());
        QCOMPARE(clipboard->text(), QStringLiteral("theirs"));
    }

    void onlyTheFocusedAppsReadCounts() {
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        X11Peer app;
        QVERIFY(app.start());
        QVERIFY(clipboard->clear());
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        // What a window manager says has the focus.
        const xcb_window_t focused = app.id();
        xcb_change_property(connection->get(), XCB_PROP_MODE_REPLACE, connection->root(),
                            connection->atom("_NET_ACTIVE_WINDOW"), XCB_ATOM_WINDOW, 32, 1, &focused);
        connection->flush();

        X11Peer manager;
        QVERIFY(manager.start());
        QVERIFY(clipboard->own(textFormats(QStringLiteral("ours"))));
        manager.request("UTF8_STRING");
        QTRY_VERIFY_WITH_TIMEOUT(manager.readDone.load(), 2000);
        QCOMPARE(clipboard->requests(), 0u);
        app.request("UTF8_STRING");
        QTRY_VERIFY_WITH_TIMEOUT(app.readDone.load(), 2000);
        QCOMPARE(clipboard->requests(), 1u);

        xcb_delete_property(connection->get(), connection->root(), connection->atom("_NET_ACTIVE_WINDOW"));
        connection->flush();
    }

    void stringIsServedAsLatin1() {
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        X11Peer peer;
        QVERIFY(peer.start());
        QVERIFY(clipboard->own(textFormats(QStringLiteral("caf\u00e9"))));
        peer.request("STRING");
        QTRY_VERIFY_WITH_TIMEOUT(peer.readDone.load(), 2000);
        QCOMPARE(peer.readBack, QByteArray("caf\xe9"));
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    WlClipboardTests fallback;
    int status = QTest::qExec(&fallback, argc, argv);
    DataControlTests wayland;
    status |= QTest::qExec(&wayland, argc, argv);
    X11ClipboardTests x11;
    status |= QTest::qExec(&x11, argc, argv);
    return status;
}

#include "desktop_clipboard_tests.moc"
