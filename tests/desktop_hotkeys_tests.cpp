#include "core/timings.h"
#include "desktop/desktop.h"
#include "desktop/hotkeys/hotkeys.h"
#include "desktop/x11/connection.h"
#include "support/private_bus.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QPointer>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>

#include <xcb/xcb_keysyms.h>
#include <xcb/xtest.h>

#include <X11/keysym.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <memory>

// A shortcut as the portal returns it: (sa{sv}).
struct GrantedShortcut {
    QString id;
    QVariantMap fields;
};

QDBusArgument &operator<<(QDBusArgument &argument, const GrantedShortcut &shortcut) {
    argument.beginStructure();
    argument << shortcut.id << shortcut.fields;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, GrantedShortcut &shortcut) {
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.fields;
    argument.endStructure();
    return argument;
}

Q_DECLARE_METATYPE(GrantedShortcut)
Q_DECLARE_METATYPE(QList<GrantedShortcut>)

namespace {

void setEnv(const char *key, const QString &value) {
    if (value.isEmpty())
        qunsetenv(key);
    else
        qputenv(key, value.toUtf8());
}

void requireTool(const QString &tool, bool present) {
    if (present)
        return;
    const QString text = QStringLiteral("missing ") + tool;
    if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
        QFAIL(qPrintable(text));
    QSKIP(qPrintable(text));
}

QVariantMap optionsOf(const QDBusMessage &message) {
    if (message.arguments().isEmpty())
        return {};
    const QVariant raw = message.arguments().constLast();
    if (raw.userType() == qMetaTypeId<QDBusArgument>()) {
        QVariantMap options;
        raw.value<QDBusArgument>() >> options;
        return options;
    }
    return raw.toMap();
}

QString requestPath(const QDBusMessage &message) {
    QString sender = message.service();
    if (sender.startsWith(QLatin1Char(':')))
        sender = sender.mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
        .arg(sender, optionsOf(message).value(QStringLiteral("handle_token")).toString());
}

class RequestAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Request")
public:
    explicit RequestAdaptor(QObject *parent) : QDBusAbstractAdaptor(parent) {}
signals:
    void Response(uint response, const QVariantMap &results);
};

// The portal's session object. Activated and Deactivated are not its signals.
class SessionAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.GlobalShortcuts")
public:
    explicit SessionAdaptor(QObject *parent) : QDBusAbstractAdaptor(parent) {}
signals:
    void Activated(const QDBusObjectPath &sessionHandle, const QString &shortcutId, qulonglong timestamp,
                   const QVariantMap &options);
    void Deactivated(const QDBusObjectPath &sessionHandle, const QString &shortcutId, qulonglong timestamp,
                     const QVariantMap &options);
};

struct Bind {
    QString id;
    QString trigger;
    QString description;
};

class FakePortal : public QDBusVirtualObject {
public:
    QDBusConnection *bus = nullptr;
    bool refuse = false;
    bool holdBind = false;
    // Empty means the desktop kept that shortcut and gave it no key.
    QString trigger = QStringLiteral("Ctrl+Alt+Space");
    QString editTrigger = QStringLiteral("Super+Alt+E");
    int configureCalls = 0;
    int bindCalls = 0;
    int closeCalls = 0;
    QList<Bind> binds;
    QString session;
    QString failure;
    SessionAdaptor *sessionSignals = nullptr;

    // xdg-desktop-portal emits these from the desktop object, with the session
    // as the first argument (desktop-portal/global-shortcuts.c).
    void press(const QString &id = QStringLiteral("dictation")) { emitShortcut(true, session, false, id); }
    void release(const QString &id = QStringLiteral("dictation")) { emitShortcut(false, session, false, id); }
    void pressFromSessionPath() { emitShortcut(true, session, true, QStringLiteral("dictation")); }

    void closeSession() {
        if (!bus || session.isEmpty())
            return;
        QDBusMessage signal = QDBusMessage::createSignal(session, QStringLiteral("org.freedesktop.portal.Session"),
                                                         QStringLiteral("Closed"));
        signal << QVariantMap{};
        bus->send(signal);
    }

    void changeShortcut(const QString &next) {
        if (!bus || session.isEmpty())
            return;
        trigger = next;
        announce();
    }

    void changeEdit(const QString &next) {
        if (!bus || session.isEmpty())
            return;
        editTrigger = next;
        announce();
    }

    void releaseBind() {
        holdBind = false;
        if (!m_held)
            return;
        emit m_held->findChild<RequestAdaptor *>()->Response(m_heldCode, m_heldResults);
        m_held = nullptr;
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        const QString interface = message.interface();
        const QString member = message.member();
        if (interface == QLatin1String("org.freedesktop.DBus.Properties") && member == QLatin1String("Get")) {
            const QString target = message.arguments().value(0).toString();
            const QString property = message.arguments().value(1).toString();
            if (target == QLatin1String("org.freedesktop.portal.GlobalShortcuts") && property == QLatin1String("version"))
                connection.send(message.createReply(QVariant::fromValue(QDBusVariant(1u))));
            else
                connection.send(message.createErrorReply(QDBusError::UnknownProperty, property));
            return true;
        }
        if (interface == QLatin1String("org.freedesktop.host.portal.Registry")) {
            connection.send(message.createReply());
            return true;
        }
        if (interface == QLatin1String("org.freedesktop.portal.GlobalShortcuts") && member == QLatin1String("CreateSession"))
            return createSession(message, connection);
        if (interface == QLatin1String("org.freedesktop.portal.GlobalShortcuts") && member == QLatin1String("BindShortcuts"))
            return bind(message, connection);
        if (interface == QLatin1String("org.freedesktop.portal.Request") && member == QLatin1String("Close")) {
            ++closeCalls;
            connection.send(message.createReply());
            return true;
        }
        if (interface == QLatin1String("org.freedesktop.portal.GlobalShortcuts")
            && member == QLatin1String("ConfigureShortcuts")) {
            ++configureCalls;
            return answer(message, connection, 0, {});
        }
        connection.send(message.createErrorReply(QDBusError::UnknownMethod, member));
        return true;
    }

    QString introspect(const QString &) const override { return {}; }

private:
    bool answer(const QDBusMessage &message, const QDBusConnection &connection, uint code, const QVariantMap &results) {
        if (!bus)
            return false;
        const QString path = requestPath(message);
        auto *object = new QObject;
        m_objects.append(object);
        new RequestAdaptor(object);
        if (!bus->registerObject(path, object, QDBusConnection::ExportAdaptors)) {
            failure = bus->lastError().message();
            connection.send(message.createErrorReply(QDBusError::Failed, failure));
            return true;
        }
        connection.send(message.createReply());
        emit object->findChild<RequestAdaptor *>()->Response(code, results);
        return true;
    }

    bool createSession(const QDBusMessage &message, const QDBusConnection &connection) {
        QString sender = message.service();
        if (sender.startsWith(QLatin1Char(':')))
            sender = sender.mid(1);
        sender.replace(QLatin1Char('.'), QLatin1Char('_'));
        QString token = optionsOf(message).value(QStringLiteral("session_handle_token")).toString();
        if (token.isEmpty())
            token = QStringLiteral("session");
        session = QStringLiteral("/org/freedesktop/portal/desktop/session/%1/%2").arg(sender, token);
        auto *object = new QObject;
        m_objects.append(object);
        sessionSignals = new SessionAdaptor(object);
        if (bus && !bus->registerObject(session, object, QDBusConnection::ExportAdaptors))
            failure = bus->lastError().message();
        return answer(message, connection, 0, {{QStringLiteral("session_handle"), session}});
    }

    bool bind(const QDBusMessage &message, const QDBusConnection &connection) {
        ++bindCalls;
        if (message.arguments().size() >= 2 && message.arguments().at(1).userType() == qMetaTypeId<QDBusArgument>()) {
            const QDBusArgument argument = message.arguments().at(1).value<QDBusArgument>();
            argument.beginArray();
            while (!argument.atEnd()) {
                argument.beginStructure();
                Bind called;
                QVariantMap fields;
                argument >> called.id >> fields;
                argument.endStructure();
                called.trigger = fields.value(QStringLiteral("preferred_trigger")).toString();
                called.description = fields.value(QStringLiteral("description")).toString();
                binds.append(called);
            }
            argument.endArray();
        }
        QVariantMap results;
        if (!refuse)
            results.insert(QStringLiteral("shortcuts"), QVariant::fromValue(shortcutList()));
        if (!holdBind)
            return answer(message, connection, refuse ? 1u : 0u, results);
        return hold(message, connection, refuse ? 1u : 0u, results);
    }

    QList<GrantedShortcut> shortcutList() const {
        QVariantMap dictate;
        dictate.insert(QStringLiteral("description"), QStringLiteral("Hold to dictate"));
        dictate.insert(QStringLiteral("trigger_description"), trigger);
        QVariantMap edit;
        edit.insert(QStringLiteral("description"), QStringLiteral("Hold for Hey Kivi"));
        edit.insert(QStringLiteral("trigger_description"), editTrigger);
        return {GrantedShortcut{QStringLiteral("dictation"), dictate},
                GrantedShortcut{QStringLiteral("edit"), edit}};
    }

    void announce() {
        QDBusMessage signal = QDBusMessage::createSignal(
            QStringLiteral("/org/freedesktop/portal/desktop"),
            QStringLiteral("org.freedesktop.portal.GlobalShortcuts"), QStringLiteral("ShortcutsChanged"));
        signal << QVariant::fromValue(QDBusObjectPath(session)) << QVariant::fromValue(shortcutList());
        bus->send(signal);
    }

    void emitShortcut(bool pressed, const QString &path, bool fromSession, const QString &id) {
        if (fromSession) {
            if (!sessionSignals)
                return;
            if (pressed)
                emit sessionSignals->Activated(QDBusObjectPath(path), id, 0, {});
            else
                emit sessionSignals->Deactivated(QDBusObjectPath(path), id, 0, {});
            return;
        }
        if (!bus || path.isEmpty())
            return;
        QDBusMessage signal = QDBusMessage::createSignal(
            QStringLiteral("/org/freedesktop/portal/desktop"),
            QStringLiteral("org.freedesktop.portal.GlobalShortcuts"),
            pressed ? QStringLiteral("Activated") : QStringLiteral("Deactivated"));
        signal << QVariant::fromValue(QDBusObjectPath(path)) << id << qulonglong(0) << QVariantMap{};
        bus->send(signal);
    }

    bool hold(const QDBusMessage &message, const QDBusConnection &connection, uint code, const QVariantMap &results) {
        if (!bus)
            return false;
        const QString path = requestPath(message);
        auto *object = new QObject;
        m_objects.append(object);
        new RequestAdaptor(object);
        if (!bus->registerObject(path, object, QDBusConnection::ExportAdaptors)) {
            failure = bus->lastError().message();
            connection.send(message.createErrorReply(QDBusError::Failed, failure));
            return true;
        }
        connection.send(message.createReply(QVariant::fromValue(QDBusObjectPath(path))));
        m_held = object;
        m_heldCode = code;
        m_heldResults = results;
        return true;
    }

    QList<QObject *> m_objects;
    QPointer<QObject> m_held;
    uint m_heldCode = 0;
    QVariantMap m_heldResults;
};

xcb_keycode_t keycodeFor(xcb_connection_t *connection, xcb_keysym_t keysym) {
    xcb_key_symbols_t *symbols = xcb_key_symbols_alloc(connection);
    xcb_keycode_t found = 0;
    if (symbols) {
        if (xcb_keycode_t *codes = xcb_key_symbols_get_keycode(symbols, keysym)) {
            for (xcb_keycode_t *code = codes; *code != XCB_NO_SYMBOL; ++code) {
                if (xcb_key_symbols_get_keysym(symbols, *code, 0) == keysym) {
                    found = *code;
                    break;
                }
            }
            if (!found)
                found = codes[0];
            std::free(codes);
        }
        xcb_key_symbols_free(symbols);
    }
    return found;
}

void stop(QProcess &process) {
    if (process.state() == QProcess::NotRunning)
        return;
    process.terminate();
    if (!process.waitForFinished(2000))
        process.kill();
    process.waitForFinished(2000);
}

} // namespace

class DesktopHotkeysTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_home;
    QProcess m_bus;
    QProcess m_xvfb;
    QDBusConnection m_server = QDBusConnection(QString());
    FakePortal m_portal;
    bool m_busOk = false;
    bool m_xOk = false;
    std::unique_ptr<kivi::desktop::X11Connection> m_x;

    void isolate() {
        setEnv("XDG_CURRENT_DESKTOP", {});
        setEnv("WAYLAND_DISPLAY", {});
        setEnv("HYPRLAND_INSTANCE_SIGNATURE", {});
        setEnv("SWAYSOCK", {});
    }

    void wayland(const QString &desktop) {
        isolate();
        setEnv("XDG_CURRENT_DESKTOP", desktop);
        setEnv("WAYLAND_DISPLAY", QStringLiteral("wayland-test"));
    }

    QString displayFailure() {
        return QStringLiteral("Xvfb state %1 code %2 display %3 stderr %4")
            .arg(int(m_xvfb.state()))
            .arg(m_xvfb.exitCode())
            .arg(QString::fromUtf8(qgetenv("DISPLAY")))
            .arg(QString::fromUtf8(m_xvfb.readAllStandardError()));
    }

    bool openDisplay() {
        requireTool(QStringLiteral("Xvfb"), m_xOk);
        for (int attempt = 0; attempt < 5 && !m_x; ++attempt) {
            if (m_xvfb.state() != QProcess::Running)
                return false;
            m_x = kivi::desktop::X11Connection::open();
            if (!m_x)
                QTest::qWait(50);
        }
        if (!m_x)
            return false;
        const xcb_query_extension_reply_t *extension = xcb_get_extension_data(m_x->get(), &xcb_test_id);
        if (!extension || !extension->present)
            return false;
        const uint32_t off = XCB_AUTO_REPEAT_MODE_OFF;
        xcb_change_keyboard_control(m_x->get(), XCB_KB_AUTO_REPEAT_MODE, &off);
        m_x->flush();
        return true;
    }

    void tap(xcb_keycode_t code, bool press) {
        xcb_test_fake_input(m_x->get(), press ? XCB_KEY_PRESS : XCB_KEY_RELEASE, code, XCB_CURRENT_TIME, XCB_NONE, 0, 0,
                            0);
        m_x->flush();
    }

    void modifiers(bool down) {
        tap(code(XK_Super_L), down);
        tap(code(XK_Alt_L), down);
    }

    xcb_keycode_t code(xcb_keysym_t keysym) const { return keycodeFor(m_x->get(), keysym); }

private slots:
    void initTestCase() {
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        qunsetenv("DBUS_SESSION_BUS_ADDRESS");
        qunsetenv("SWAYSOCK");
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        qunsetenv("XDG_CURRENT_DESKTOP");
        qunsetenv("XAUTHORITY");
        QVERIFY(m_home.isValid());
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", m_home.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", m_home.filePath(QStringLiteral("data")).toUtf8());
        qputenv("XDG_CACHE_HOME", m_home.filePath(QStringLiteral("cache")).toUtf8());
        const QString runtime = m_home.filePath(QStringLiteral("runtime"));
        QVERIFY(QDir().mkpath(runtime));
        QVERIFY(QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());

        qDBusRegisterMetaType<GrantedShortcut>();
        qDBusRegisterMetaType<QList<GrantedShortcut>>();
        if (!QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) {
            m_bus.setProcessChannelMode(QProcess::SeparateChannels);
            m_bus.start(QStringLiteral("dbus-daemon"),
                        support::privateBusArguments(m_home.path()) << QStringLiteral("--print-address"));
            if (m_bus.waitForReadyRead(5000)) {
                const QString address = QString::fromUtf8(m_bus.readLine().trimmed());
                if (address.startsWith(QLatin1String("unix:"))) {
                    qputenv("DBUS_SESSION_BUS_ADDRESS", address.toUtf8());
                    m_server = QDBusConnection::connectToBus(address, QStringLiteral("fake-portal"));
                    m_portal.bus = &m_server;
                    m_busOk = m_server.isConnected() && m_server.registerService(QStringLiteral("org.freedesktop.portal.Desktop"))
                              && m_server.registerVirtualObject(QStringLiteral("/org/freedesktop/portal/desktop"), &m_portal);
                }
            }
        }

        if (!QStandardPaths::findExecutable(QStringLiteral("Xvfb")).isEmpty()) {
            const int first = 80 + int(QCoreApplication::applicationPid() % 10);
            for (int n = first; n < first + 10 && !m_xOk; ++n) {
                if (QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(n)))
                    continue;
                m_xvfb.setProcessChannelMode(QProcess::SeparateChannels);
                m_xvfb.start(QStringLiteral("Xvfb"), {QStringLiteral(":%1").arg(n), QStringLiteral("-screen"),
                                                      QStringLiteral("0"), QStringLiteral("640x480x24"),
                                                      QStringLiteral("-nolisten"), QStringLiteral("tcp"),
                                                      QStringLiteral("-ac")});
                if (!m_xvfb.waitForStarted(2000))
                    continue;
                QTest::qWait(200);
                if (m_xvfb.state() != QProcess::Running)
                    continue;
                qputenv("DISPLAY", QStringLiteral(":%1").arg(n).toUtf8());
                if (kivi::desktop::X11Connection::open())
                    m_xOk = true;
                else {
                    stop(m_xvfb);
                    qunsetenv("DISPLAY");
                }
            }
        }
    }

    void cleanupTestCase() {
        m_x.reset();
        stop(m_xvfb);
        stop(m_bus);
    }

    void cleanup() {
        m_x.reset();
        isolate();
        m_portal.refuse = false;
        m_portal.holdBind = false;
        m_portal.trigger = QStringLiteral("Ctrl+Alt+Space");
        m_portal.editTrigger = QStringLiteral("Super+Alt+E");
        m_portal.binds.clear();
        m_portal.configureCalls = 0;
        m_portal.bindCalls = 0;
        m_portal.closeCalls = 0;
        m_portal.releaseBind();
    }

    void swayLinesAreExact() {
        setEnv("SWAYSOCK", m_home.filePath(QStringLiteral("sway.sock")));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QVERIFY(!hotkeys->status().ok);
        QCOMPARE(hotkeys->status().job, QStringLiteral("Shortcuts"));
        QCOMPARE(hotkeys->status().detail.english(), QStringLiteral("Paste these lines into the sway config."));
        QCOMPARE(hotkeys->status().bindings,
                 QStringList({QStringLiteral("bindsym --no-repeat Alt+space exec kivi --dictation toggle"),
                              QStringLiteral("bindsym --no-repeat Alt_R exec kivi --dictation start"),
                              QStringLiteral("bindsym --release Alt_R exec kivi --dictation stop"),
                              QStringLiteral("bindsym --no-repeat Super+Alt+e exec kivi --edit toggle")}));
        QVERIFY(!hotkeys->held());
    }

    void hyprlandLinesAreExact() {
        wayland(QStringLiteral("Hyprland"));
        setEnv("HYPRLAND_INSTANCE_SIGNATURE", QStringLiteral("sig"));
        const int binds = m_portal.binds.size();
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QCOMPARE(m_portal.binds.size(), binds);
        QCOMPARE(m_portal.configureCalls, 0);
        QVERIFY(!hotkeys->status().ok);
        QCOMPARE(hotkeys->status().detail.english(), QStringLiteral("Paste these lines into the Hyprland config."));
        QCOMPARE(hotkeys->status().bindings,
                 QStringList({QStringLiteral("bind = ALT, space, exec, kivi --dictation toggle"),
                              QStringLiteral("bind = , Alt_R, exec, kivi --dictation start"),
                              QStringLiteral("bindr = , Alt_R, exec, kivi --dictation stop"),
                              QStringLiteral("bind = SUPER ALT, E, exec, kivi --edit toggle")}));
    }

    void otherDesktopsNameTheCommands() {
        setEnv("XDG_CURRENT_DESKTOP", QStringLiteral("XFCE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QVERIFY(!hotkeys->status().ok);
        QVERIFY(hotkeys->status().bindings.isEmpty());
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("Kivi can't grab keys on this desktop. Bind Alt+Space to kivi --dictation toggle, "
                                "Right Alt's press to kivi --dictation start and its release to kivi --dictation stop, "
                                "and Super+Alt+E to kivi --edit toggle."));
    }

    void gnomeWithoutAPortalSaysSo() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        QVERIFY(m_server.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop")));
        wayland(QStringLiteral("ubuntu:GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QVERIFY(m_server.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));
        QVERIFY(!hotkeys->status().ok);
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("This desktop has no global shortcut portal. Bind a shortcut that runs kivi --dictation "
                                "toggle, and Super+Alt+E to kivi --edit toggle."));
    }

    void portalBindsTheHoldKeyOnce() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Hold to dictate: Ctrl+Alt+Space. Hold for Hey Kivi: Super+Alt+E."));
        QVERIFY2(hotkeys->status().ok, qPrintable(hotkeys->status().detail.english() + " / " + m_portal.failure));
        QCOMPARE(m_portal.configureCalls, 0);
        QCOMPARE(m_portal.binds.size(), 2);
        QCOMPARE(m_portal.binds.at(0).id, QStringLiteral("dictation"));
        QCOMPARE(m_portal.binds.at(0).trigger, QStringLiteral("CTRL+ALT+space"));
        QCOMPARE(m_portal.binds.at(0).description, QStringLiteral("Hold to dictate"));
        QCOMPARE(m_portal.binds.at(1).id, QStringLiteral("edit"));
        QCOMPARE(m_portal.binds.at(1).trigger, QStringLiteral("ALT+LOGO+e"));
        const int binds = m_portal.binds.size();
        hotkeys->requestAccess();
        QCOMPARE(m_portal.binds.size(), binds);
    }

    void portalRepeatsAreOneHoldAndALostReleaseEndsIt() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        m_portal.press();
        m_portal.press();
        QTest::qWait(50);
        QCOMPARE(seen.size(), 1);
        QCOMPARE(seen.at(0).action, HotkeyEvent::Dictate);
        QVERIFY(seen.at(0).pressed);
        QTest::qWait(400);
        QVERIFY(hotkeys->held());
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 2000);
        QCOMPARE(seen.size(), 2);
        QVERIFY(!seen.at(1).pressed);
    }

    void portalDeactivatedReleasesImmediately() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("plasma"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        m_portal.release();
        QTRY_VERIFY(!hotkeys->held());
        QCOMPARE(seen.size(), 2);
        QTest::qWait(1200);
        QCOMPARE(seen.size(), 2);
    }

    void refusedPortalAsksAgain() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        m_portal.refuse = true;
        auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Allow the dictation and Hey Kivi shortcuts, or ask again."));
        QVERIFY(!hotkeys->status().ok);
        m_portal.refuse = false;
        const int binds = m_portal.binds.size();
        hotkeys->requestAccess();
        QTRY_VERIFY(hotkeys->status().ok);
        QCOMPARE(m_portal.binds.size(), binds + 2);
        QCOMPARE(m_portal.binds.at(binds).id, QStringLiteral("dictation"));
        QCOMPARE(m_portal.binds.at(binds).trigger, QStringLiteral("CTRL+ALT+space"));
        QCOMPARE(m_portal.binds.at(binds + 1).id, QStringLiteral("edit"));
        QCOMPARE(m_portal.binds.at(binds + 1).trigger, QStringLiteral("ALT+LOGO+e"));
        QCOMPARE(m_portal.configureCalls, 0);
    }

    void secondStartBindsTheSameShortcut() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto first = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(first->status().ok);
        const auto second = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(second->status().ok);
        QCOMPARE(m_portal.configureCalls, 0);
        QCOMPARE(m_portal.binds.size(), 4);
        QCOMPARE(m_portal.binds.at(0).id, m_portal.binds.at(2).id);
        QCOMPARE(m_portal.binds.at(1).id, m_portal.binds.at(3).id);
        QCOMPARE(m_portal.binds.at(0).trigger, m_portal.binds.at(2).trigger);
        QCOMPARE(m_portal.binds.at(1).trigger, m_portal.binds.at(3).trigger);
    }

    void x11HoldSurvivesLocksAndRepeats() {
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        const xcb_keycode_t alt = code(XK_Alt_R);
        const xcb_keycode_t num = code(XK_Num_Lock);
        const xcb_keycode_t caps = code(XK_Caps_Lock);
        QVERIFY(alt && num && caps);
        const auto hotkeys = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY2(hotkeys->status().ok, qPrintable(hotkeys->status().detail.english()));
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("Hold Right Alt to dictate. Hold Super+Alt+E for Hey Kivi. Bind Alt+Space to kivi "
                                "--dictation toggle."));
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });

        tap(code(XK_space), true);
        tap(code(XK_space), false);
        QTest::qWait(40);
        QVERIFY(seen.isEmpty());

        tap(alt, true);
        QTRY_VERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 1);
        tap(alt, false);
        tap(alt, true);
        QTest::qWait(15);
        QCOMPARE(seen.size(), 1);
        QVERIFY(hotkeys->held());
        tap(alt, false);
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 500);
        QCOMPARE(seen.size(), 2);

        xcb_query_pointer_reply_t *before =
            xcb_query_pointer_reply(m_x->get(), xcb_query_pointer(m_x->get(), m_x->root()), nullptr);
        const uint16_t mask = before ? before->mask : 0;
        std::free(before);
        tap(num, true);
        tap(num, false);
        tap(caps, true);
        tap(caps, false);
        QTest::qWait(30);
        xcb_query_pointer_reply_t *after =
            xcb_query_pointer_reply(m_x->get(), xcb_query_pointer(m_x->get(), m_x->root()), nullptr);
        const uint16_t locked = after ? after->mask : mask;
        std::free(after);
        QVERIFY2(locked != mask, "NumLock or CapsLock did not change the modifier state");
        tap(alt, true);
        QTRY_VERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 3);
        tap(alt, false);
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 500);
    }

    void x11ReportsAGrabConflict() {
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        const xcb_keycode_t alt = code(XK_Alt_R);
        QVERIFY(alt);
        xcb_connection_t *other = xcb_connect(nullptr, nullptr);
        QVERIFY(!xcb_connection_has_error(other));
        xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(other)).data;
        xcb_generic_error_t *error = xcb_request_check(
            other, xcb_grab_key_checked(other, 0, screen->root, XCB_MOD_MASK_ANY, alt, XCB_GRAB_MODE_ASYNC,
                                        XCB_GRAB_MODE_ASYNC));
        QVERIFY2(!error, "the test could not take the grab it uses as a conflict");
        auto blocked = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY(!blocked->status().ok);
        QCOMPARE(blocked->status().detail.english(),
                 QStringLiteral("Right Alt is already used by another program. Hold Super+Alt+E for Hey Kivi."));
        xcb_ungrab_key(other, alt, screen->root, XCB_MOD_MASK_ANY);
        xcb_flush(other);
        std::free(xcb_get_input_focus_reply(other, xcb_get_input_focus(other), nullptr));
        xcb_disconnect(other);
        blocked.reset();
        const auto again = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY2(again->status().ok, qPrintable(again->status().detail.english()));
    }

    void grantedTriggerIsTheOneTheDesktopReturned() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        m_portal.trigger = QStringLiteral("Alt+X");
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Hold to dictate: Alt+X. Hold for Hey Kivi: Super+Alt+E."));
    }

    void portalPressComesFromTheDesktopObject() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        m_portal.release();
        QTRY_VERIFY(!hotkeys->held());
    }

    void sessionPathPressIsIgnored() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        m_portal.pressFromSessionPath();
        QTest::qWait(150);
        QVERIFY(!hotkeys->held());
    }

    void holdWithoutRepeatDoesNotEndItself() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        QTest::qWait(1200);
        QVERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 1);
        QVERIFY(seen.at(0).pressed);
    }

    void lostReleaseEndsAtTheNextPress() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        QTest::qWait(1200);
        QVERIFY(hotkeys->held());
        m_portal.press();
        QTRY_COMPARE(seen.size(), 2);
        QVERIFY(!seen.at(1).pressed);
        QVERIFY(hotkeys->held());
        m_portal.release();
        QTRY_VERIFY(!hotkeys->held());
        QCOMPARE(seen.size(), 2);
    }

    void emptyTriggerIsNoKey() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        m_portal.trigger = QString();
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("The desktop gave the dictation shortcut no key. Choose another, or ask again. "
                                    "Hold for Hey Kivi: Super+Alt+E."));
        QVERIFY(!hotkeys->status().ok);
    }

    void closedSessionIsNotStillBound() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        const QString first = m_portal.session;
        const int binds = m_portal.binds.size();
        m_portal.closeSession();
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->status().ok || m_portal.binds.size() > binds, 1000);
        m_portal.pressFromSessionPath();
        QTest::qWait(80);
        if (hotkeys->status().ok) {
            QVERIFY(m_portal.session != first);
            m_portal.press();
            QTRY_VERIFY(hotkeys->held());
        }
    }

    void changedShortcutIsShown() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("plasma"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        m_portal.changeShortcut(QStringLiteral("Alt+Space"));
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Hold to dictate: Alt+Space. Hold for Hey Kivi: Super+Alt+E."));
        QVERIFY(hotkeys->status().ok);
        m_portal.changeShortcut(QString());
        QTRY_VERIFY(!hotkeys->status().ok);
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("The desktop gave the dictation shortcut no key. Choose another, or ask again. "
                                "Hold for Hey Kivi: Super+Alt+E."));
    }

    void bindDialogWaitsHalfAnHour() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        m_portal.holdBind = true;
        QThread thread;
        auto *host = new QObject;
        host->moveToThread(&thread);
        std::unique_ptr<kivi::desktop::Hotkeys> hotkeys;
        std::atomic<bool> made{false};
        thread.start();
        QMetaObject::invokeMethod(host, [&] {
            hotkeys = kivi::desktop::makeHotkeys(nullptr);
            made = true;
        }, Qt::QueuedConnection);
        const auto finish = [&] {
            m_portal.releaseBind();
            QElapsedTimer clock;
            clock.start();
            while (!made.load() && clock.elapsed() < 70000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                QThread::msleep(20);
            }
            if (made.load())
                QMetaObject::invokeMethod(host, [&] { hotkeys.reset(); }, Qt::BlockingQueuedConnection);
            thread.quit();
            thread.wait(2000);
            host->deleteLater();
            QCoreApplication::processEvents();
        };
        QTRY_VERIFY_WITH_TIMEOUT(m_portal.bindCalls >= 1, 2000);
        const bool returned = QTest::qWaitFor([&] { return made.load(); }, 500);
        if (!returned) {
            finish();
            QFAIL("binding did not return while the dialog was unanswered");
        }
        int longest = 0;
        QMetaObject::invokeMethod(host, [&] {
            const auto timers = hotkeys->findChildren<QTimer *>();
            for (const QTimer *timer : timers)
                longest = std::max(longest, timer->interval());
        }, Qt::BlockingQueuedConnection);
        QCOMPARE(longest, Kivi::kTimings.desktop.shortcutApproval);
        QCOMPARE(m_portal.closeCalls, 0);
        finish();
    }

    void workerServesWhileTheDialogIsUnanswered() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        m_portal.holdBind = true;
        std::unique_ptr<kivi::desktop::Desktop> desk;
        std::atomic<bool> built{false};
        auto *starter = QThread::create([&] {
            desk = kivi::desktop::Desktop::create([] {
                kivi::desktop::Backends parts;
                parts.hotkeys = kivi::desktop::makeHotkeys(nullptr);
                return parts;
            });
            built = true;
        });
        starter->start();
        const auto finish = [&] {
            m_portal.releaseBind();
            QElapsedTimer clock;
            clock.start();
            while (starter->isRunning() && clock.elapsed() < 70000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                starter->wait(50);
            }
        };
        QTRY_VERIFY_WITH_TIMEOUT(m_portal.bindCalls >= 1, 3000);
        const bool returned = QTest::qWaitFor([&] { return built.load(); }, 500);
        if (!returned) {
            finish();
            starter->wait(2000);
            delete starter;
            QFAIL("the worker did not return while the shortcut dialog was unanswered");
        }
        starter->wait(1000);
        QObject context;
        bool served = false;
        desk->focusedWindow(&context, [&](const std::optional<FocusedWindow> &) { served = true; });
        QTRY_VERIFY(served);
        QVERIFY(m_portal.holdBind);
        QVERIFY(m_portal.closeCalls == 0);
        finish();
        desk.reset();
        delete starter;
    }

    void x11WinsOverAPortalDesktop() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        wayland(QStringLiteral("GNOME"));
        const int binds = m_portal.binds.size();
        const auto hotkeys = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY(hotkeys->status().ok);
        QCOMPARE(m_portal.binds.size(), binds);
        QVERIFY(hotkeys->status().detail.english().startsWith(QStringLiteral("Hold Right Alt")));
    }

    void portalBindsTheHeyKiviKey() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY2(hotkeys->status().ok, qPrintable(hotkeys->status().detail.english()));
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("Hold to dictate: Ctrl+Alt+Space. Hold for Hey Kivi: Super+Alt+E."));
        QCOMPARE(m_portal.binds.size(), 2);
        QCOMPARE(m_portal.binds.at(0).id, QStringLiteral("dictation"));
        QCOMPARE(m_portal.binds.at(0).trigger, QStringLiteral("CTRL+ALT+space"));
        QCOMPARE(m_portal.binds.at(1).id, QStringLiteral("edit"));
        QCOMPARE(m_portal.binds.at(1).trigger, QStringLiteral("ALT+LOGO+e"));
        QCOMPARE(m_portal.binds.at(1).description, QStringLiteral("Hold for Hey Kivi"));
    }

    void portalEditPressAndRelease() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press(QStringLiteral("edit"));
        QTRY_VERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 1);
        QCOMPARE(seen.at(0).action, HotkeyEvent::Edit);
        QVERIFY(seen.at(0).pressed);
        m_portal.release(QStringLiteral("edit"));
        QTRY_VERIFY(!hotkeys->held());
        QCOMPARE(seen.size(), 2);
        QCOMPARE(seen.at(1).action, HotkeyEvent::Edit);
        QVERIFY(!seen.at(1).pressed);
    }

    void portalEditRepeatsAreOneHoldAndALostReleaseEndsIt() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press(QStringLiteral("edit"));
        QTRY_VERIFY(hotkeys->held());
        m_portal.press(QStringLiteral("edit"));
        m_portal.press(QStringLiteral("edit"));
        QTest::qWait(50);
        QCOMPARE(seen.size(), 1);
        QCOMPARE(seen.at(0).action, HotkeyEvent::Edit);
        QVERIFY(seen.at(0).pressed);
        QTest::qWait(400);
        QVERIFY(hotkeys->held());
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 2000);
        QCOMPARE(seen.size(), 2);
        QCOMPARE(seen.at(1).action, HotkeyEvent::Edit);
        QVERIFY(!seen.at(1).pressed);
    }

    void portalEndingPressLetsGoWithoutARelease() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        QTest::qWait(1200);
        QVERIFY(hotkeys->held());
        m_portal.press();
        QTRY_COMPARE(seen.size(), 2);
        QVERIFY(!seen.at(1).pressed);
        QVERIFY(hotkeys->held());
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 2000);
        QCOMPARE(seen.size(), 2);
    }

    void portalEndingPressLetsGoOnlyAfterRepeatsStop() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        QTest::qWait(1200);
        m_portal.press();
        QTRY_COMPARE(seen.size(), 2);
        QVERIFY(hotkeys->held());
        m_portal.press();
        QTest::qWait(400);
        QVERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 2000);
        QCOMPARE(seen.size(), 2);
    }

    void portalEditEndingPressLetsGoWithoutARelease() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("plasma"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press(QStringLiteral("edit"));
        QTRY_VERIFY(hotkeys->held());
        QTest::qWait(1200);
        m_portal.press(QStringLiteral("edit"));
        QTRY_COMPARE(seen.size(), 2);
        QCOMPARE(seen.at(1).action, HotkeyEvent::Edit);
        QVERIFY(!seen.at(1).pressed);
        QVERIFY(hotkeys->held());
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 2000);
        QCOMPARE(seen.size(), 2);
    }

    void heldWhileEitherPortalKeyIsHeld() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        m_portal.press(QStringLiteral("edit"));
        QTRY_VERIFY(hotkeys->held());
        m_portal.release();
        QTRY_VERIFY(hotkeys->held());
        m_portal.release(QStringLiteral("edit"));
        QTRY_VERIFY(!hotkeys->held());
    }

    void portalLostReleaseDoesNotEndTheOtherKey() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        m_portal.press();
        QTRY_VERIFY(hotkeys->held());
        m_portal.press(QStringLiteral("edit"));
        m_portal.press(QStringLiteral("edit"));
        QTRY_VERIFY_WITH_TIMEOUT(seen.size() == 3, 2000);
        QVERIFY(hotkeys->held());
        QCOMPARE(seen.at(2).action, HotkeyEvent::Edit);
        QVERIFY(!seen.at(2).pressed);
        m_portal.release();
        QTRY_VERIFY(!hotkeys->held());
        QCOMPARE(seen.size(), 4);
        QCOMPARE(seen.at(3).action, HotkeyEvent::Dictate);
        QVERIFY(!seen.at(3).pressed);
    }

    void portalStatusNamesAMissingHeyKiviKey() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("GNOME"));
        m_portal.editTrigger = QString();
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Hold to dictate: Ctrl+Alt+Space. The desktop gave the Hey Kivi shortcut no key. "
                                    "Choose another, or ask again."));
        QVERIFY(!hotkeys->status().ok);
    }

    void portalStatusNamesAMissingDictationKey() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("KDE"));
        m_portal.trigger = QString();
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("The desktop gave the dictation shortcut no key. Choose another, or ask again. "
                                    "Hold for Hey Kivi: Super+Alt+E."));
        QVERIFY(!hotkeys->status().ok);
    }

    void changedEditShortcutIsShown() {
        requireTool(QStringLiteral("dbus-daemon"), m_busOk);
        wayland(QStringLiteral("plasma"));
        const auto hotkeys = kivi::desktop::makeHotkeys(nullptr);
        QTRY_VERIFY(hotkeys->status().ok);
        m_portal.changeEdit(QStringLiteral("Super+E"));
        QTRY_COMPARE(hotkeys->status().detail.english(),
                     QStringLiteral("Hold to dictate: Ctrl+Alt+Space. Hold for Hey Kivi: Super+E."));
        m_portal.changeEdit(QString());
        QTRY_VERIFY(!hotkeys->status().ok);
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("Hold to dictate: Ctrl+Alt+Space. The desktop gave the Hey Kivi shortcut no key. "
                                "Choose another, or ask again."));
    }

    void x11EditPressAndRelease() {
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        const xcb_keycode_t letter = code(XK_e);
        QVERIFY(letter && code(XK_Super_L) && code(XK_Alt_L));
        const auto hotkeys = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY2(hotkeys->status().ok, qPrintable(hotkeys->status().detail.english()));
        QCOMPARE(hotkeys->status().detail.english(),
                 QStringLiteral("Hold Right Alt to dictate. Hold Super+Alt+E for Hey Kivi. Bind Alt+Space to kivi "
                                "--dictation toggle."));
        QList<HotkeyEvent> seen;
        connect(hotkeys.get(), &kivi::desktop::Hotkeys::event, this,
                [&](const HotkeyEvent &event) { seen.append(event); });
        modifiers(true);
        tap(letter, true);
        QTRY_VERIFY(hotkeys->held());
        QCOMPARE(seen.size(), 1);
        QCOMPARE(seen.at(0).action, HotkeyEvent::Edit);
        QVERIFY(seen.at(0).pressed);
        tap(letter, false);
        tap(letter, true);
        QTest::qWait(15);
        QCOMPARE(seen.size(), 1);
        QVERIFY(hotkeys->held());
        tap(letter, false);
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 500);
        QCOMPARE(seen.size(), 2);
        QCOMPARE(seen.at(1).action, HotkeyEvent::Edit);
        QVERIFY(!seen.at(1).pressed);
        modifiers(false);
    }

    void x11NamesAnEditGrabConflict() {
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        const xcb_keycode_t letter = code(XK_e);
        QVERIFY(letter);
        xcb_connection_t *other = xcb_connect(nullptr, nullptr);
        QVERIFY(!xcb_connection_has_error(other));
        xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(other)).data;
        xcb_generic_error_t *error = xcb_request_check(
            other, xcb_grab_key_checked(other, 0, screen->root, XCB_MOD_MASK_ANY, letter, XCB_GRAB_MODE_ASYNC,
                                        XCB_GRAB_MODE_ASYNC));
        QVERIFY2(!error, "the test could not take the grab it uses as a conflict");
        const auto blocked = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY(!blocked->status().ok);
        QCOMPARE(blocked->status().detail.english(),
                 QStringLiteral("Hold Right Alt to dictate. Super+Alt+E is already used by another program."));
        xcb_ungrab_key(other, letter, screen->root, XCB_MOD_MASK_ANY);
        xcb_flush(other);
        std::free(xcb_get_input_focus_reply(other, xcb_get_input_focus(other), nullptr));
        xcb_disconnect(other);
    }

    void heldWhileEitherX11KeyIsHeld() {
        QVERIFY2(openDisplay(), qPrintable(displayFailure()));
        const xcb_keycode_t alt = code(XK_Alt_R);
        const xcb_keycode_t letter = code(XK_e);
        QVERIFY(alt && letter);
        const auto hotkeys = kivi::desktop::makeHotkeys(m_x.get());
        QVERIFY2(hotkeys->status().ok, qPrintable(hotkeys->status().detail.english()));
        tap(alt, true);
        QTRY_VERIFY(hotkeys->held());
        modifiers(true);
        tap(letter, true);
        QTRY_VERIFY(hotkeys->held());
        tap(alt, false);
        QTest::qWait(80);
        QVERIFY(hotkeys->held());
        tap(letter, false);
        QTRY_VERIFY_WITH_TIMEOUT(!hotkeys->held(), 500);
        modifiers(false);
    }
};

QTEST_GUILESS_MAIN(DesktopHotkeysTests)
#include "desktop_hotkeys_tests.moc"
