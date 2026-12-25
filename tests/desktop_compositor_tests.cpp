// The compositor of this session: Hyprland, sway, KWin, X11, or nothing.

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <QDBusConnection>
#include <QDBusMessage>

#include "desktop/compositor/compositor.h"
#include "desktop/window/sway_ipc.h"

#include "support/files.h"

#include <cstdlib>

#include <xcb/xcb.h>

using namespace support;

namespace {

struct Quiet {
    ScopedEnv hypr{"HYPRLAND_INSTANCE_SIGNATURE", ""};
    ScopedEnv sway{"SWAYSOCK", ""};
    ScopedEnv desktop{"XDG_CURRENT_DESKTOP", ""};
    ScopedEnv display{"DISPLAY", ""};
    ScopedEnv wayland{"WAYLAND_DISPLAY", ""};
};

int matchingLines(const QString &path, const QByteArray &needle) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    int count = 0;
    while (!file.atEnd())
        if (file.readLine().contains(needle))
            ++count;
    return count;
}

QString hyprSocket(const QString &runtime, const QString &signature) {
    return runtime + "/hypr/" + signature + "/.socket2.sock";
}

bool writeHyprctl(const QString &directory) {
    const QByteArray dir = directory.toUtf8();
    return writeExecutable(directory + "/hyprctl",
                           "#!/bin/bash\n"
                           "echo \"$*\" >> '" + dir + "/calls'\n"
                           "if [[ \"$*\" == *getoption* ]]; then\n"
                           "  cat '" + dir + "/rounding.json'\n"
                           "elif [[ \"$*\" == *monitors* ]]; then\n"
                           "  cp '" + dir + "/monitors.json' '" + dir + "/monitors.snap'\n"
                           "  if [[ -f '" + dir + "/monitors.sleep' ]]; then sleep 0.4; fi\n"
                           "  cat '" + dir + "/monitors.snap'\n"
                           "else\n"
                           "  echo '{}'\n"
                           "fi\n");
}

class Xvfb {
public:
    ~Xvfb() { stop(); }

    bool start() {
        if (QStandardPaths::findExecutable(QStringLiteral("Xvfb")).isEmpty())
            return false;
        for (int n = 80; n < 100; ++n) {
            const QString socket = QStringLiteral("/tmp/.X11-unix/X%1").arg(n);
            if (QFile::exists(socket))
                continue;
            m_process.start(QStringLiteral("Xvfb"), {QStringLiteral(":%1").arg(n), QStringLiteral("-screen"),
                                                     QStringLiteral("0"), QStringLiteral("1280x720x24"),
                                                     QStringLiteral("-nolisten"), QStringLiteral("tcp"),
                                                     QStringLiteral("-ac")});
            if (!m_process.waitForStarted(2000))
                return false;
            for (int i = 0; i < 50 && m_process.state() == QProcess::Running && !QFile::exists(socket); ++i)
                QThread::msleep(20);
            if (m_process.state() == QProcess::Running && QFile::exists(socket)) {
                m_display = QStringLiteral(":%1").arg(n);
                return true;
            }
            m_process.kill();
            m_process.waitForFinished(1000);
        }
        return false;
    }

    QString display() const { return m_display; }

    void stop() {
        if (m_process.state() == QProcess::NotRunning)
            return;
        m_process.terminate();
        if (!m_process.waitForFinished(1000))
            m_process.kill();
    }

private:
    QProcess m_process;
    QString m_display;
};

void skipIfMissing(const QString &tool) {
    if (!QStandardPaths::findExecutable(tool).isEmpty())
        return;
    if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
        QFAIL(qPrintable(QStringLiteral("missing ") + tool));
    QSKIP(qPrintable(QStringLiteral("missing ") + tool));
}

class FakeKWin : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.KWin")

public:
    QString name = QStringLiteral("DP-1");

public slots:
    QString activeOutputName() { return name; }

signals:
    void activeOutputChanged(const QString &name);
};

} // namespace

class DesktopCompositorTests : public QObject {
    Q_OBJECT

private slots:
    void emptyDesktopSaysNothing() {
        Quiet quiet;
        const auto compositor = kivi::desktop::makeCompositor();
        QVERIFY(compositor);
        QCOMPARE(compositor->focusedOutput(), QString());
        QCOMPARE(compositor->cornerRadius(), 0);
    }

    void gnomeWaylandSaysNothing() {
        Quiet quiet;
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "ubuntu:GNOME");
        ScopedEnv wayland("WAYLAND_DISPLAY", "wayland-9");
        Xvfb xvfb;
        if (xvfb.start()) {
            ScopedEnv display("DISPLAY", xvfb.display().toUtf8());
            int screenNumber = 0;
            xcb_connection_t *connection = xcb_connect(nullptr, &screenNumber);
            QVERIFY(!xcb_connection_has_error(connection));
            xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
            const QRect box = QGuiApplication::primaryScreen()->geometry();
            const xcb_window_t window = xcb_generate_id(connection);
            xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screen->root, int16_t(box.center().x()),
                              int16_t(box.center().y()), 20, 20, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
                              0, nullptr);
            xcb_map_window(connection, window);
            xcb_intern_atom_reply_t *atom = xcb_intern_atom_reply(
                connection, xcb_intern_atom(connection, 0, 18, "_NET_ACTIVE_WINDOW"), nullptr);
            QVERIFY(atom);
            xcb_change_property(connection, XCB_PROP_MODE_REPLACE, screen->root, atom->atom, XCB_ATOM_WINDOW, 32, 1,
                                &window);
            std::free(atom);
            xcb_flush(connection);
            QVERIFY(!QGuiApplication::primaryScreen()->name().isEmpty());
            const auto compositor = kivi::desktop::makeCompositor();
            QTRY_COMPARE(compositor->focusedOutput(), QString());
            QCOMPARE(compositor->cornerRadius(), 0);
            xcb_disconnect(connection);
            return;
        }
        const auto compositor = kivi::desktop::makeCompositor();
        QCOMPARE(compositor->focusedOutput(), QString());
        QCOMPARE(compositor->cornerRadius(), 0);
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        Quiet quiet;
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        QVERIFY(writeHyprctl(runtime.path()));
        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":4}"));
        QVERIFY(write(runtime.filePath("monitors.json"), "[]"));
        const QString signature = QStringLiteral("sig");
        QVERIFY(QDir().mkpath(runtime.filePath("hypr/" + signature)));
        ScopedEnv path("PATH", (runtime.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv xdg("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        ScopedEnv hypr("HYPRLAND_INSTANCE_SIGNATURE", signature.toUtf8());
        QLocalServer events;
        const QString socket = hyprSocket(runtime.path(), signature);
        QFile::remove(socket);
        QVERIFY(events.listen(socket));

        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(matchingLines(runtime.filePath("calls"), "getoption"), 2);
        QTRY_COMPARE(compositor->cornerRadius(), 4);

        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(matchingLines(runtime.filePath("calls"), "getoption"), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(matchingLines(runtime.filePath("calls"), "getoption"), 2);
        hyprland->write("oaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(compositor->cornerRadius(), 10);
        QCOMPARE(matchingLines(runtime.filePath("calls"), "getoption"), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        Quiet quiet;
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        QVERIFY(writeHyprctl(runtime.path()));
        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":4}"));
        QVERIFY(write(runtime.filePath("monitors.json"), "[]"));
        const QString signature = QStringLiteral("sig");
        QVERIFY(QDir().mkpath(runtime.filePath("hypr/" + signature)));
        ScopedEnv path("PATH", (runtime.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv xdg("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        ScopedEnv hypr("HYPRLAND_INSTANCE_SIGNATURE", signature.toUtf8());

        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_COMPARE(compositor->cornerRadius(), 4);

        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":8}"));
        QLocalServer events;
        const QString socket = hyprSocket(runtime.path(), signature);
        QFile::remove(socket);
        QVERIFY(events.listen(socket));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(compositor->cornerRadius(), 8);
    }

    void focusedmonDropsTheWorkspace() {
        Quiet quiet;
        QTemporaryDir runtime;
        QVERIFY(writeHyprctl(runtime.path()));
        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":0}"));
        QVERIFY(write(runtime.filePath("monitors.json"), R"([{"name":"HDMI-A-1","focused":true}])"));
        const QString signature = QStringLiteral("sig");
        QVERIFY(QDir().mkpath(runtime.filePath("hypr/" + signature)));
        ScopedEnv path("PATH", (runtime.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv xdg("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        ScopedEnv hypr("HYPRLAND_INSTANCE_SIGNATURE", signature.toUtf8());
        QLocalServer events;
        const QString socket = hyprSocket(runtime.path(), signature);
        QFile::remove(socket);
        QVERIFY(events.listen(socket));

        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("HDMI-A-1"));

        hyprland->write("focusedmon>>DP-1,1\n");
        hyprland->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-1"));
        hyprland->write("focusedmonv2>>eDP-1,3\n");
        hyprland->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("eDP-1"));
    }

    void focusedmonWinsOverTheMonitorsQuery() {
        Quiet quiet;
        QTemporaryDir runtime;
        QVERIFY(writeHyprctl(runtime.path()));
        QVERIFY(write(runtime.filePath("rounding.json"), "{\"int\":0}"));
        QVERIFY(write(runtime.filePath("monitors.json"), R"([{"name":"HDMI-A-1","focused":true}])"));
        QVERIFY(write(runtime.filePath("monitors.sleep"), ""));
        const QString signature = QStringLiteral("sig");
        QVERIFY(QDir().mkpath(runtime.filePath("hypr/" + signature)));
        ScopedEnv path("PATH", (runtime.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv xdg("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        ScopedEnv hypr("HYPRLAND_INSTANCE_SIGNATURE", signature.toUtf8());
        QLocalServer events;
        const QString socket = hyprSocket(runtime.path(), signature);
        QFile::remove(socket);
        QVERIFY(events.listen(socket));

        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_VERIFY(QFile::exists(runtime.filePath("monitors.snap")));
        QVERIFY(write(runtime.filePath("monitors.json"), R"([{"name":"DP-1","focused":true}])"));
        hyprland->write("focusedmon>>DP-1,1\n");
        hyprland->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-1"));
        QTest::qWait(600);
        QCOMPARE(compositor->focusedOutput(), QStringLiteral("DP-1"));
    }

    void swayFocusedOutputFollowsTheWorkspace() {
        Quiet quiet;
        QTemporaryDir runtime;
        const QString socketPath = runtime.filePath("sway.sock");
        QLocalServer server;
        QLocalSocket *client = nullptr;
        QByteArray buffer;
        QByteArray outputs = R"([{"name":"DP-1","focused":true},{"name":"HDMI-A-1","focused":false}])";
        QVERIFY(server.listen(socketPath));
        connect(&server, &QLocalServer::newConnection, &server, [&] {
            client = server.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, client, [&] {
                buffer += client->readAll();
                while (auto message = kivi::desktop::sway::take(buffer)) {
                    const QByteArray payload = message->first == kivi::desktop::sway::kGetOutputs
                                                   ? outputs
                                                   : QByteArrayLiteral("{\"success\":true}");
                    client->write(kivi::desktop::sway::frame(message->first, payload));
                    client->flush();
                }
            });
        });
        ScopedEnv sway("SWAYSOCK", socketPath.toUtf8());
        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-1"));
        QVERIFY(client);
        const QByteArray focus = R"({"change":"focus","current":{"output":"HDMI-A-1","focused":true}})";
        client->write(kivi::desktop::sway::frame(0x80000000u, focus));
        client->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("HDMI-A-1"));

        outputs = R"([{"name":"DP-2","focused":true}])";
        client->write(kivi::desktop::sway::frame(0x80000001u, R"({"change":"focus"})"));
        client->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-2"));
    }

    void swayKeepsFocusWhenAnOldOutputReplyArrives() {
        Quiet quiet;
        QTemporaryDir runtime;
        const QString socketPath = runtime.filePath(QStringLiteral("sway.sock"));
        QLocalServer server;
        QVERIFY(server.listen(socketPath));
        ScopedEnv sway("SWAYSOCK", socketPath.toUtf8());
        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_VERIFY(server.hasPendingConnections());
        QLocalSocket *client = server.nextPendingConnection();
        QVERIFY(client);
        QByteArray buffer;
        int getOutputs = 0;
        auto drain = [&] {
            buffer += client->readAll();
            while (auto message = kivi::desktop::sway::take(buffer)) {
                if (message->first == kivi::desktop::sway::kGetOutputs)
                    ++getOutputs;
            }
        };
        QTRY_VERIFY((drain(), getOutputs >= 1));

        const QByteArray focus = R"({"change":"focus","current":{"output":"HDMI-A-1","focused":true}})";
        client->write(kivi::desktop::sway::frame(0x80000000u, focus));
        client->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("HDMI-A-1"));

        client->write(kivi::desktop::sway::frame(0x80000001u, QByteArrayLiteral(R"({"change":"focus"})")));
        client->flush();
        QCoreApplication::processEvents();
        drain();
        const int inflight = getOutputs;

        const QByteArray stale = R"([{"name":"DP-1","focused":true}])";
        client->write(kivi::desktop::sway::frame(kivi::desktop::sway::kGetOutputs, stale));
        client->flush();
        QTRY_VERIFY((drain(), getOutputs > inflight || compositor->focusedOutput() != QLatin1String("HDMI-A-1")));
        QCOMPARE(compositor->focusedOutput(), QStringLiteral("HDMI-A-1"));

        const QByteArray fresh = R"([{"name":"DP-2","focused":true}])";
        client->write(kivi::desktop::sway::frame(kivi::desktop::sway::kGetOutputs, fresh));
        client->flush();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-2"));
    }

    void kdeActiveOutputNameAndSignal() {
        Quiet quiet;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
                QFAIL("no session bus");
            QSKIP("no session bus");
        }
        FakeKWin kwin;
        if (!bus.registerService(QStringLiteral("org.kde.KWin"))
            || !bus.registerObject(QStringLiteral("/KWin"), &kwin,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
            QSKIP("could not publish a fake KWin");
        }
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("DP-1"));
        emit kwin.activeOutputChanged(QStringLiteral("HDMI-A-1"));
        QTRY_COMPARE(compositor->focusedOutput(), QStringLiteral("HDMI-A-1"));
        bus.unregisterObject(QStringLiteral("/KWin"));
        bus.unregisterService(QStringLiteral("org.kde.KWin"));
    }

    void x11FollowsTheActiveWindow() {
        skipIfMissing(QStringLiteral("Xvfb"));
        Quiet quiet;
        Xvfb xvfb;
        QVERIFY(xvfb.start());
        ScopedEnv display("DISPLAY", xvfb.display().toUtf8());

        int screenNumber = 0;
        xcb_connection_t *connection = xcb_connect(nullptr, &screenNumber);
        QVERIFY(!xcb_connection_has_error(connection));
        xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
        const QRect box = QGuiApplication::primaryScreen()->geometry();
        const int width = 20;
        const int height = 20;
        const int x = box.x() + box.width() / 2 - width / 2;
        const int y = box.y() + box.height() / 2 - height / 2;
        const xcb_window_t window = xcb_generate_id(connection);
        xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screen->root, int16_t(x), int16_t(y),
                          uint16_t(width), uint16_t(height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, 0,
                          nullptr);
        xcb_map_window(connection, window);
        xcb_intern_atom_reply_t *atom = xcb_intern_atom_reply(
            connection, xcb_intern_atom(connection, 0, 18, "_NET_ACTIVE_WINDOW"), nullptr);
        QVERIFY(atom);
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, screen->root, atom->atom, XCB_ATOM_WINDOW, 32, 1, &window);
        std::free(atom);
        xcb_flush(connection);

        QVERIFY(!QGuiApplication::primaryScreen()->name().isEmpty());
        const auto compositor = kivi::desktop::makeCompositor();
        QTRY_COMPARE(compositor->focusedOutput(), QGuiApplication::primaryScreen()->name());

        const QPoint outside(100000, 100000);
        QVERIFY(!QGuiApplication::primaryScreen()->geometry().contains(outside));
        const uint32_t coords[] = {uint32_t(outside.x()), uint32_t(outside.y())};
        xcb_configure_window(connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, coords);
        xcb_flush(connection);
        QTRY_COMPARE(compositor->focusedOutput(), QString());
        xcb_disconnect(connection);
    }
};

int main(int argc, char **argv) {
    // The default offscreen screen has an empty name, which cannot prove that a
    // window moved off it. Name the screen before Qt reads the platform.
    const QString config = QStringLiteral("/tmp/kivi-compositor-offscreen.json");
    QFile file(config);
    if (!file.open(QIODevice::WriteOnly)
        || file.write(R"({"screens":[{"name":"DP-1","x":0,"y":0,"width":800,"height":800}]})") < 0)
        return 1;
    file.close();
    qputenv("QT_QPA_PLATFORM", ("offscreen:configfile=" + config).toUtf8());
    QApplication app(argc, argv);
    DesktopCompositorTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "desktop_compositor_tests.moc"
