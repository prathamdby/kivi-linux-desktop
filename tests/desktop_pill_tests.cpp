// The pill stays above other windows, passes clicks through, and follows the
// focused screen. X11 runs on a private Xvfb; layer-shell runs on a private sway.

#include "core/paths.h"
#include "desktop/pill/surface.h"
#include "ui/kivi_theme.h"
#include "ui/pill.h"
#include "ui/pill_window.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRasterWindow>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <QtTest>

#include <LayerShellQt/Window>

#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xtest.h>

#include <cstdlib>
#include <memory>

namespace {

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &data) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QJsonObject readJson(const QString &path) {
    return QJsonDocument::fromJson(readFile(path)).object();
}

QString missingTool(const QStringList &tools) {
    for (const QString &tool : tools) {
        if (QStandardPaths::findExecutable(tool).isEmpty())
            return tool;
    }
    return {};
}

void requireTool(const QString &tool) {
    if (tool.isEmpty())
        return;
    const QString message = QStringLiteral("missing ") + tool;
    if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
        QFAIL(qPrintable(message));
    QSKIP(qPrintable(message));
}

class EnvGuard {
public:
    EnvGuard() { save(); }
    ~EnvGuard() { restore(); }

private:
    void save() {
        platform = qgetenv("QT_QPA_PLATFORM");
        desktop = qgetenv("XDG_CURRENT_DESKTOP");
        session = qgetenv("XDG_SESSION_DESKTOP");
        wayland = qgetenv("WAYLAND_DISPLAY");
        display = qgetenv("DISPLAY");
        runtime = qgetenv("KIVI_RUNTIME_DIR");
    }
    void restore() {
        qputenv("QT_QPA_PLATFORM", platform);
        qputenv("XDG_CURRENT_DESKTOP", desktop);
        qputenv("XDG_SESSION_DESKTOP", session);
        qputenv("WAYLAND_DISPLAY", wayland);
        qputenv("DISPLAY", display);
        qputenv("KIVI_RUNTIME_DIR", runtime);
    }
    QByteArray platform, desktop, session, wayland, display, runtime;
};

class ClickWindow : public QRasterWindow {
public:
    explicit ClickWindow(const QString &path) : m_path(path) {}

protected:
    void mousePressEvent(QMouseEvent *event) override {
        ++m_clicks;
        save();
        QRasterWindow::mousePressEvent(event);
    }
    void showEvent(QShowEvent *event) override {
        save();
        QRasterWindow::showEvent(event);
    }

private:
    void save() {
        writeFile(m_path, QJsonDocument(QJsonObject{{QStringLiteral("id"), static_cast<qint64>(winId())},
                                                    {QStringLiteral("clicks"), m_clicks}})
                                 .toJson());
    }
    QString m_path;
    int m_clicks = 0;
};

int runX11Target(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const bool fullscreen = argc >= 4 && qstrcmp(argv[3], "fullscreen") == 0;
    ClickWindow window(QString::fromLocal8Bit(argv[2]));
    window.setTitle(QStringLiteral("kivi-target"));
    if (fullscreen) {
        window.showFullScreen();
    } else {
        window.setGeometry(0, 0, 1920, 200);
        window.show();
    }
    return app.exec();
}

int runX11Pill(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QString path = QString::fromLocal8Bit(argv[2]);
    const bool top = argc < 4 || qstrcmp(argv[3], "bottom") != 0;
    auto surface = kivi::desktop::makePillSurface();
    QWindow window;
    window.setTitle(QStringLiteral("kivi-pill"));
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!surface || !screen || !surface->attach(&window)) {
        writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("error"), QStringLiteral("no surface")}}).toJson());
        return 2;
    }
    const QSize size = KiviPill::windowSize(1.3);
    surface->place(screen, top, size, KiviPill::layerMargins(1.3, top, screen->geometry().width()));
    QTimer::singleShot(100, &app, [&] {
        writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("id"), static_cast<qint64>(window.winId())},
                                                   {QStringLiteral("x"), window.x()},
                                                   {QStringLiteral("y"), window.y()},
                                                   {QStringLiteral("w"), window.width()},
                                                   {QStringLiteral("h"), window.height()},
                                                   {QStringLiteral("screenWidth"), screen->geometry().width()},
                                                   {QStringLiteral("screenHeight"), screen->geometry().height()},
                                                   {QStringLiteral("platform"), app.platformName()}})
                                .toJson());
    });
    return app.exec();
}

int runWaylandTarget(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QRasterWindow window;
    window.setTitle(QStringLiteral("kivi-target"));
    window.resize(320, 200);
    window.show();
    QTimer::singleShot(100, &app, [&] {
        writeFile(QString::fromLocal8Bit(argv[2]),
                  QJsonDocument(QJsonObject{{QStringLiteral("title"), window.title()}}).toJson());
    });
    return app.exec();
}

int runWaylandPill(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QString path = QString::fromLocal8Bit(argv[2]);
    auto surface = kivi::desktop::makePillSurface();
    QWindow window;
    window.setTitle(QStringLiteral("kivi-pill"));
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!surface || !screen || !surface->attach(&window)) {
        writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("error"), QStringLiteral("no surface")},
                                                   {QStringLiteral("platform"), app.platformName()}})
                                .toJson());
        return 2;
    }
    surface->place(screen, true, KiviPill::windowSize(1.3),
                   KiviPill::layerMargins(1.3, true, screen->geometry().width()));
    QTimer::singleShot(200, &app, [&] {
        writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("platform"), app.platformName()},
                                                   {QStringLiteral("title"), window.title()}})
                                .toJson());
    });
    return app.exec();
}

class FakeCompositor : public kivi::desktop::Compositor {
public:
    using kivi::desktop::Compositor::Compositor;
    QString focusedOutput() override { return m_name; }
    int cornerRadius() override { return m_radius; }
    void setName(const QString &name) {
        m_name = name;
        emit focusedOutputChanged();
    }
    void setRadius(int radius) { m_radius = radius; }

private:
    QString m_name;
    int m_radius = 0;
};

class CountingSurface : public kivi::desktop::PillSurface {
public:
    bool attach(QWindow *) override { return true; }
    void place(QScreen *, bool, const QSize &, const QMargins &) override { ++m_places; }
    int places() const { return m_places; }

private:
    int m_places = 0;
};

int runFollow(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QString path = QString::fromLocal8Bit(argv[2]);
    auto surface = kivi::desktop::makePillSurface();
    QWindow window;
    const QList<QScreen *> screens = QGuiApplication::screens();
    QStringList names;
    for (QScreen *screen : screens)
        names << (screen ? screen->name() : QString());
    if (!surface || screens.size() < 2 || !surface->attach(&window)) {
        writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("error"), QStringLiteral("need two screens")},
                                                   {QStringLiteral("screens"), names.join(QLatin1Char(','))},
                                                   {QStringLiteral("platform"), app.platformName()}})
                                .toJson());
        return 2;
    }
    auto *layer = LayerShellQt::Window::get(&window);
    FakeCompositor compositor;
    compositor.setName(screens.at(0)->name());
    kivi::ui::PillPlacement placement(&window, *surface, compositor);
    placement.setLayout(true, 1.3);
    QCoreApplication::processEvents();
    QTest::qWait(200);
    const QString first = layer && layer->screen() ? layer->screen()->name() : QString();
    compositor.setName(screens.at(1)->name());
    QCoreApplication::processEvents();
    QTest::qWait(200);
    const QString second = layer && layer->screen() ? layer->screen()->name() : QString();
    writeFile(path, QJsonDocument(QJsonObject{{QStringLiteral("first"), first},
                                               {QStringLiteral("second"), second},
                                               {QStringLiteral("screen0"), screens.at(0)->name()},
                                               {QStringLiteral("screen1"), screens.at(1)->name()},
                                               {QStringLiteral("wantsActive"), layer && layer->wantsToBeOnActiveScreen()},
                                               {QStringLiteral("platform"), app.platformName()}})
                            .toJson());
    return 0;
}

class HeldProcess {
public:
    ~HeldProcess() { stop(); }
    QProcess &process() { return m_process; }
    void stop() {
        if (m_process.state() == QProcess::NotRunning)
            return;
        m_process.terminate();
        if (!m_process.waitForFinished(1000))
            m_process.kill();
        m_process.waitForFinished(1000);
    }

private:
    QProcess m_process;
};

QProcessEnvironment privateEnv(const QTemporaryDir &dir) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("HOME"), dir.path());
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), dir.filePath(QStringLiteral("config")));
    env.insert(QStringLiteral("XDG_DATA_HOME"), dir.filePath(QStringLiteral("data")));
    env.insert(QStringLiteral("XDG_CACHE_HOME"), dir.filePath(QStringLiteral("cache")));
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), dir.filePath(QStringLiteral("runtime")));
    env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    env.remove(QStringLiteral("DISPLAY"));
    env.remove(QStringLiteral("SWAYSOCK"));
    return env;
}

struct X11Session {
    QTemporaryDir dir;
    HeldProcess xvfb;
    HeldProcess openbox;
    QByteArray display;
    QString error;

    bool start() {
        if (!dir.isValid()) {
            error = QStringLiteral("temp dir");
            return false;
        }
        const QString runtime = dir.filePath(QStringLiteral("runtime"));
        QDir().mkpath(runtime);
        QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        int number = -1;
        for (int candidate = 50; candidate < 90; ++candidate) {
            if (!QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(candidate))) {
                number = candidate;
                break;
            }
        }
        if (number < 0) {
            error = QStringLiteral("no free display");
            return false;
        }
        display = QByteArray(":") + QByteArray::number(number);
        QProcessEnvironment env = privateEnv(dir);
        xvfb.process().setProcessEnvironment(env);
        xvfb.process().setStandardErrorFile(dir.filePath(QStringLiteral("xvfb.err")));
        xvfb.process().start(QStringLiteral("Xvfb"),
                             {QString::fromUtf8(display), QStringLiteral("-screen"), QStringLiteral("0"),
                              QStringLiteral("1920x1080x24"), QStringLiteral("-ac"), QStringLiteral("-nolisten"),
                              QStringLiteral("tcp")});
        const QString socket = QStringLiteral("/tmp/.X11-unix/X%1").arg(number);
        QElapsedTimer timer;
        timer.start();
        while (!QFile::exists(socket) && timer.elapsed() < 5000)
            QThread::msleep(50);
        if (!QFile::exists(socket) || !xvfb.process().waitForStarted(1000)) {
            error = QString::fromUtf8(readFile(dir.filePath(QStringLiteral("xvfb.err"))));
            return false;
        }
        env.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(display));
        openbox.process().setProcessEnvironment(env);
        openbox.process().setStandardErrorFile(dir.filePath(QStringLiteral("openbox.err")));
        openbox.process().start(QStringLiteral("openbox"), {QStringLiteral("--sm-disable")});
        if (!openbox.process().waitForStarted(2000)) {
            error = QString::fromUtf8(readFile(dir.filePath(QStringLiteral("openbox.err"))));
            return false;
        }
        QThread::msleep(300);
        return true;
    }

    QProcessEnvironment helperEnv() const {
        QProcessEnvironment env = privateEnv(dir);
        env.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(display));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("xcb"));
        return env;
    }
};

struct SwaySession {
    QTemporaryDir dir;
    HeldProcess sway;
    QByteArray wayland;
    QString socket;
    QString error;

    bool start() {
        if (!dir.isValid()) {
            error = QStringLiteral("temp dir");
            return false;
        }
        const QString runtime = dir.filePath(QStringLiteral("runtime"));
        QDir().mkpath(runtime);
        QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QProcessEnvironment env = privateEnv(dir);
        env.insert(QStringLiteral("WLR_BACKENDS"), QStringLiteral("headless"));
        env.insert(QStringLiteral("WLR_RENDERER"), QStringLiteral("pixman"));
        env.insert(QStringLiteral("WLR_LIBINPUT_NO_DEVICES"), QStringLiteral("1"));
        env.insert(QStringLiteral("WLR_HEADLESS_OUTPUTS"), QStringLiteral("2"));
        if (!writeFile(dir.filePath(QStringLiteral("sway.conf")), "default_border none\n")) {
            error = QStringLiteral("sway.conf");
            return false;
        }
        sway.process().setProcessEnvironment(env);
        sway.process().setStandardOutputFile(dir.filePath(QStringLiteral("sway.log")));
        sway.process().setStandardErrorFile(dir.filePath(QStringLiteral("sway.err")));
        sway.process().start(QStringLiteral("sway"),
                             {QStringLiteral("-c"), dir.filePath(QStringLiteral("sway.conf"))});
        QElapsedTimer timer;
        timer.start();
        QDir runtimeDir(runtime);
        while (timer.elapsed() < 15000) {
            const QStringList sockets = runtimeDir.entryList({QStringLiteral("sway-ipc.*.sock")}, QDir::System);
            const QStringList displays = runtimeDir.entryList({QStringLiteral("wayland-*")}, QDir::System);
            if (!sockets.isEmpty() && !displays.isEmpty() && sway.process().state() != QProcess::NotRunning) {
                socket = runtimeDir.filePath(sockets.first());
                wayland = displays.first().toUtf8();
                return true;
            }
            if (sway.process().state() == QProcess::NotRunning && timer.elapsed() > 500)
                break;
            QThread::msleep(50);
        }
        error = QString::fromUtf8(readFile(dir.filePath(QStringLiteral("sway.err"))));
        return false;
    }

    QProcessEnvironment helperEnv() const {
        QProcessEnvironment env = privateEnv(dir);
        env.insert(QStringLiteral("WAYLAND_DISPLAY"), QString::fromUtf8(wayland));
        env.insert(QStringLiteral("SWAYSOCK"), socket);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), dir.filePath(QStringLiteral("runtime")));
        return env;
    }
};

xcb_connection_t *connectDisplay(const QByteArray &display) {
    return xcb_connect(display.constData(), nullptr);
}

xcb_window_t rootWindow(xcb_connection_t *connection) {
    const xcb_setup_t *setup = xcb_get_setup(connection);
    xcb_screen_t *screen = xcb_setup_roots_iterator(setup).data;
    return screen ? screen->root : 0;
}

xcb_window_t topLevel(xcb_connection_t *connection, xcb_window_t window, xcb_window_t root) {
    while (window && window != root) {
        xcb_query_tree_reply_t *reply = xcb_query_tree_reply(connection, xcb_query_tree(connection, window), nullptr);
        if (!reply)
            return window;
        const xcb_window_t parent = reply->parent;
        free(reply);
        if (parent == root || parent == 0)
            return window;
        window = parent;
    }
    return window;
}

int stackingIndex(xcb_connection_t *connection, xcb_window_t root, xcb_window_t window) {
    xcb_query_tree_reply_t *reply = xcb_query_tree_reply(connection, xcb_query_tree(connection, root), nullptr);
    if (!reply)
        return -1;
    xcb_window_t *children = xcb_query_tree_children(reply);
    const int count = xcb_query_tree_children_length(reply);
    int index = -1;
    for (int i = 0; i < count; ++i) {
        if (children[i] == window)
            index = i;
    }
    free(reply);
    return index;
}

xcb_get_geometry_reply_t *geometry(xcb_connection_t *connection, xcb_window_t window) {
    return xcb_get_geometry_reply(connection, xcb_get_geometry(connection, window), nullptr);
}

xcb_window_t inputFocus(xcb_connection_t *connection) {
    xcb_get_input_focus_reply_t *reply =
        xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr);
    if (!reply)
        return 0;
    const xcb_window_t window = reply->focus;
    free(reply);
    return window;
}

void clickAt(xcb_connection_t *connection, xcb_window_t root, int x, int y) {
    xcb_test_fake_input(connection, XCB_MOTION_NOTIFY, 0, XCB_CURRENT_TIME, root, int16_t(x), int16_t(y), 0);
    xcb_flush(connection);
    free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr));
    xcb_test_fake_input(connection, XCB_BUTTON_PRESS, 1, XCB_CURRENT_TIME, root, 0, 0, 0);
    xcb_test_fake_input(connection, XCB_BUTTON_RELEASE, 1, XCB_CURRENT_TIME, root, 0, 0, 0);
    xcb_flush(connection);
    free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr));
}

void restack(xcb_connection_t *connection, xcb_window_t window, uint32_t mode) {
    xcb_configure_window(connection, window, XCB_CONFIG_WINDOW_STACK_MODE, &mode);
    xcb_flush(connection);
}

int inputRectangles(xcb_connection_t *connection, xcb_window_t window) {
    xcb_shape_get_rectangles_reply_t *reply = xcb_shape_get_rectangles_reply(
        connection, xcb_shape_get_rectangles(connection, window, XCB_SHAPE_SK_INPUT), nullptr);
    if (!reply)
        return -1;
    const int count = xcb_shape_get_rectangles_rectangles_length(reply);
    free(reply);
    return count;
}

bool focusedNameIs(const SwaySession &session, const QString &name, QString *found) {
    QProcess process;
    process.setProcessEnvironment(session.helperEnv());
    process.start(QStringLiteral("swaymsg"), {QStringLiteral("-t"), QStringLiteral("get_tree")});
    if (!process.waitForFinished(3000) || process.exitCode() != 0)
        return false;
    QList<QJsonObject> nodes{QJsonDocument::fromJson(process.readAllStandardOutput()).object()};
    while (!nodes.isEmpty()) {
        const QJsonObject node = nodes.takeLast();
        if (node.value(QStringLiteral("focused")).toBool()) {
            *found = node.value(QStringLiteral("name")).toString();
            return *found == name;
        }
        for (const char *key : {"nodes", "floating_nodes"}) {
            for (const QJsonValue &child : node.value(QLatin1String(key)).toArray())
                nodes.append(child.toObject());
        }
    }
    return false;
}

} // namespace

class PillTests : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_home;

private slots:
    void initTestCase() {
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        qunsetenv("SWAYSOCK");
        QVERIFY(m_home.isValid());
        const QString runtime = m_home.filePath(QStringLiteral("runtime"));
        QVERIFY(QDir().mkpath(runtime));
        QVERIFY(QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
        qputenv("XDG_CONFIG_HOME", m_home.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", m_home.filePath(QStringLiteral("data")).toUtf8());
        qputenv("XDG_CACHE_HOME", m_home.filePath(QStringLiteral("cache")).toUtf8());
    }

    void unchangedLayoutDoesNotReplaceTheWindow() {
        QWindow window;
        CountingSurface surface;
        FakeCompositor compositor;
        QVERIFY(QGuiApplication::primaryScreen());
        kivi::ui::PillPlacement placement(&window, surface, compositor);
        placement.setLayout(false, 1.3);
        QCOMPARE(surface.places(), 1);
        placement.setLayout(false, 1.3);
        QCOMPARE(surface.places(), 1);
        placement.setLayout(true, 1.5);
        QCOMPARE(surface.places(), 2);
        placement.setLayout(true, 1.5);
        QCOMPARE(surface.places(), 2);
        compositor.setName(QStringLiteral("DP-9"));
        QCOMPARE(surface.places(), 3);
    }

    void pillThemeFollowsItsCompositor() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeCompositor compositor;
        compositor.setRadius(7);
        QObject parent;
        const auto theme = kivi::ui::makePillTheme(dir.path(), compositor, &parent);
        QVERIFY(theme);
        QCOMPARE(theme->radius(), 7);
        compositor.setRadius(4);
        QCOMPARE(theme->radius(), 4);
    }

    void gnomeWaylandChoosesXcb_data() {
        QTest::addColumn<QByteArray>("desktop");
        QTest::addColumn<QByteArray>("session");
        QTest::addColumn<QByteArray>("wayland");
        QTest::addColumn<QByteArray>("display");
        QTest::addColumn<QByteArray>("preset");
        QTest::addColumn<QByteArray>("expected");

        const QByteArray gnome("GNOME");
        const QByteArray wayland("wayland-1");
        const QByteArray display(":1");
        const QByteArray none;
        const QByteArray xcb("xcb");
        QTest::newRow("gnome") << gnome << none << wayland << display << none << xcb;
        QTest::newRow("ubuntu gnome") << QByteArray("ubuntu:GNOME") << none << wayland << display << none << xcb;
        QTest::newRow("session desktop") << none << gnome << wayland << display << none << xcb;
        QTest::newRow("no xwayland") << gnome << none << wayland << none << none << none;
        QTest::newRow("hyprland") << QByteArray("Hyprland") << none << wayland << display << none << none;
        QTest::newRow("sway") << QByteArray("sway") << none << wayland << display << none << none;
        QTest::newRow("kde") << QByteArray("KDE") << none << wayland << display << none << none;
        QTest::newRow("x11 gnome") << gnome << none << none << display << none << none;
        QTest::newRow("preset offscreen") << gnome << none << wayland << display << QByteArray("offscreen")
                                          << QByteArray("offscreen");
        QTest::newRow("preset wayland") << gnome << none << wayland << display << QByteArray("wayland") << xcb;
    }

    void gnomeWaylandChoosesXcb() {
        QFETCH(QByteArray, desktop);
        QFETCH(QByteArray, session);
        QFETCH(QByteArray, wayland);
        QFETCH(QByteArray, display);
        QFETCH(QByteArray, preset);
        QFETCH(QByteArray, expected);
        EnvGuard guard;
        qputenv("XDG_CURRENT_DESKTOP", desktop);
        qputenv("XDG_SESSION_DESKTOP", session);
        qputenv("WAYLAND_DISPLAY", wayland);
        qputenv("DISPLAY", display);
        if (preset.isEmpty())
            qunsetenv("QT_QPA_PLATFORM");
        else
            qputenv("QT_QPA_PLATFORM", preset);

        kivi::desktop::preparePillPlatform();
        QCOMPARE(qgetenv("QT_QPA_PLATFORM"), expected);
    }

    void offscreenHasNoSurface() {
        QVERIFY(!kivi::desktop::makePillSurface());
    }

    void pillLockNamesThisProcess() {
        EnvGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qputenv("KIVI_RUNTIME_DIR", dir.path().toUtf8());
        QLockFile lock(KiviPaths::runtimeDir() + QStringLiteral("/pill.lock"));
        QVERIFY(kivi::ui::takePillLock(lock));
        qint64 pid = 0;
        QString host;
        QString app;
        QVERIFY(lock.getLockInfo(&pid, &host, &app));
        QCOMPARE(pid, QCoreApplication::applicationPid());
    }

    void secondPillLeavesTheLock() {
        EnvGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qputenv("KIVI_RUNTIME_DIR", dir.path().toUtf8());
        QLockFile held(KiviPaths::runtimeDir() + QStringLiteral("/pill.lock"));
        QVERIFY(held.tryLock(1000));
        QLockFile other(KiviPaths::runtimeDir() + QStringLiteral("/pill.lock"));
        QVERIFY(!kivi::ui::takePillLock(other));
        QVERIFY(held.isLocked());
    }

    void x11PillStaysAboveAndPassesClicks() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        QVERIFY2(!xcb_connection_has_error(connection), "Xvfb connection");
        const xcb_window_t root = rootWindow(connection);
        QVERIFY(root);

        checkCovered(session, connection, root, false);
        if (QTest::currentTestFailed()) {
            xcb_disconnect(connection);
            return;
        }
        checkCovered(session, connection, root, true);
        xcb_disconnect(connection);
    }

    void swayPillUsesLayerShellAndKeepsFocus() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));

        const QString targetFile = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        target.process().setProcessEnvironment(session.helperEnv());
        target.process().setProcessChannelMode(QProcess::ForwardedErrorChannel);
        target.process().start(QCoreApplication::applicationFilePath(),
                               {QStringLiteral("--wayland-target"), targetFile});
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetFile).value(QStringLiteral("title")).toString() == QLatin1String("kivi-target"),
                                 8000);
        QString focused;
        QTRY_VERIFY_WITH_TIMEOUT(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), 8000);

        const QString pillFile = session.dir.filePath(QStringLiteral("pill.json"));
        const QString pillLog = session.dir.filePath(QStringLiteral("pill.err"));
        HeldProcess pill;
        QProcessEnvironment env = session.helperEnv();
        env.insert(QStringLiteral("WAYLAND_DEBUG"), QStringLiteral("1"));
        pill.process().setProcessEnvironment(env);
        pill.process().setStandardErrorFile(pillLog);
        pill.process().start(QCoreApplication::applicationFilePath(), {QStringLiteral("--wayland-pill"), pillFile});
        QTRY_VERIFY_WITH_TIMEOUT(readJson(pillFile).contains(QStringLiteral("platform")), 8000);
        const QJsonObject result = readJson(pillFile);
        QVERIFY2(!result.contains(QStringLiteral("error")), qPrintable(result.value(QStringLiteral("error")).toString()
                                                                        + QString::fromUtf8(readFile(pillLog).right(1500))));
        QCOMPARE(result.value(QStringLiteral("platform")).toString(), QStringLiteral("wayland"));
        QTRY_VERIFY2_WITH_TIMEOUT(readFile(pillLog).contains("zwlr_layer_shell_v1"),
                                  readFile(pillLog).right(1500).constData(), 5000);
        QVERIFY2(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused));
    }

    void pillFollowsTheFocusedOutput() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));
        const QString resultFile = session.dir.filePath(QStringLiteral("follow.json"));
        QProcess helper;
        helper.setProcessEnvironment(session.helperEnv());
        helper.setStandardErrorFile(session.dir.filePath(QStringLiteral("follow.err")));
        helper.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--follow"), resultFile});
        QVERIFY2(helper.waitForFinished(15000), qPrintable(QString::fromUtf8(readFile(session.dir.filePath(QStringLiteral("follow.err"))))));
        const QJsonObject result = readJson(resultFile);
        QVERIFY2(helper.exitCode() == 0 && !result.contains(QStringLiteral("error")),
                 qPrintable(QString::fromUtf8(QJsonDocument(result).toJson())
                            + readFile(session.dir.filePath(QStringLiteral("follow.err"))).right(1500)));
        QCOMPARE(result.value(QStringLiteral("first")).toString(), result.value(QStringLiteral("screen0")).toString());
        QCOMPARE(result.value(QStringLiteral("second")).toString(), result.value(QStringLiteral("screen1")).toString());
        QVERIFY(result.value(QStringLiteral("screen0")).toString() != result.value(QStringLiteral("screen1")).toString());
        QCOMPARE(result.value(QStringLiteral("wantsActive")).toBool(), false);
    }

private:
    void checkCovered(X11Session &session, xcb_connection_t *connection, xcb_window_t root, bool fullscreen) {
        const QString targetFile = session.dir.filePath(fullscreen ? QStringLiteral("full.json") : QStringLiteral("normal.json"));
        HeldProcess target;
        target.process().setProcessEnvironment(session.helperEnv());
        target.process().setStandardErrorFile(session.dir.filePath(QStringLiteral("target.err")));
        target.process().start(QCoreApplication::applicationFilePath(),
                               {QStringLiteral("--x11-target"), targetFile,
                                fullscreen ? QStringLiteral("fullscreen") : QStringLiteral("normal")});
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetFile).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const auto targetId = static_cast<xcb_window_t>(readJson(targetFile).value(QStringLiteral("id")).toInteger());
        xcb_set_input_focus(connection, XCB_INPUT_FOCUS_POINTER_ROOT, targetId, XCB_CURRENT_TIME);
        xcb_flush(connection);
        QThread::msleep(100);
        const xcb_window_t focusBefore = inputFocus(connection);
        QVERIFY2(focusBefore == targetId || focusBefore == topLevel(connection, targetId, root),
                 qPrintable(QStringLiteral("focus 0x%1").arg(focusBefore, 0, 16)));

        const QString pillFile = session.dir.filePath(fullscreen ? QStringLiteral("pill-full.json") : QStringLiteral("pill-normal.json"));
        HeldProcess pill;
        pill.process().setProcessEnvironment(session.helperEnv());
        pill.process().setStandardErrorFile(session.dir.filePath(QStringLiteral("pill.err")));
        pill.process().start(QCoreApplication::applicationFilePath(),
                             {QStringLiteral("--x11-pill"), pillFile, QStringLiteral("top")});
        QTRY_VERIFY_WITH_TIMEOUT(readJson(pillFile).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const QJsonObject placed = readJson(pillFile);
        QVERIFY2(!placed.contains(QStringLiteral("error")), qPrintable(placed.value(QStringLiteral("error")).toString()));
        const auto pillId = static_cast<xcb_window_t>(placed.value(QStringLiteral("id")).toInteger());
        QCOMPARE(placed.value(QStringLiteral("platform")).toString(), QStringLiteral("xcb"));
        QCOMPARE(placed.value(QStringLiteral("w")).toInt(), 90);
        QCOMPARE(placed.value(QStringLiteral("h")).toInt(), 39);
        // Xvfb's monitor need not be as large as its screen.
        const int screenWidth = placed.value(QStringLiteral("screenWidth")).toInt();
        QVERIFY(screenWidth >= 1280);
        const QSize expectedSize = KiviPill::windowSize(1.3);
        const QMargins expectedMargins = KiviPill::layerMargins(1.3, true, screenWidth);
        QCOMPARE(expectedSize, QSize(90, 39));
        QCOMPARE(expectedMargins, QMargins((screenWidth - 90) / 2, 21, 0, 0));

        QTRY_VERIFY_WITH_TIMEOUT(stackingIndex(connection, root, pillId)
                                         > stackingIndex(connection, root, topLevel(connection, targetId, root)),
                                 3000);
        std::unique_ptr<xcb_get_geometry_reply_t, decltype(&free)> geo(geometry(connection, pillId), &free);
        QVERIFY(geo);
        QCOMPARE(int(geo->x), expectedMargins.left());
        QCOMPARE(int(geo->y), expectedMargins.top());
        QCOMPARE(int(geo->width), expectedSize.width());
        QCOMPARE(int(geo->height), expectedSize.height());
        QCOMPARE(inputRectangles(connection, pillId), 0);

        const int clicksBefore = readJson(targetFile).value(QStringLiteral("clicks")).toInt();
        clickAt(connection, root, geo->x + geo->width / 2, geo->y + geo->height / 2);
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetFile).value(QStringLiteral("clicks")).toInt() > clicksBefore, 3000);
        const xcb_window_t focusAfter = inputFocus(connection);
        QVERIFY2(focusAfter == focusBefore, qPrintable(QStringLiteral("focus moved to 0x%1").arg(focusAfter, 0, 16)));
        QVERIFY(focusAfter != pillId);

        restack(connection, pillId, XCB_STACK_MODE_BELOW);
        QTRY_VERIFY_WITH_TIMEOUT(stackingIndex(connection, root, pillId)
                                         > stackingIndex(connection, root, topLevel(connection, targetId, root)),
                                 3000);
        pill.stop();

        if (fullscreen)
            checkBottom(session, connection, root, targetFile);
    }

    void checkBottom(X11Session &session, xcb_connection_t *connection, xcb_window_t root, const QString &targetFile) {
        const QString pillFile = session.dir.filePath(QStringLiteral("pill-bottom.json"));
        HeldProcess pill;
        pill.process().setProcessEnvironment(session.helperEnv());
        pill.process().start(QCoreApplication::applicationFilePath(),
                             {QStringLiteral("--x11-pill"), pillFile, QStringLiteral("bottom")});
        QTRY_VERIFY_WITH_TIMEOUT(readJson(pillFile).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const auto pillId = static_cast<xcb_window_t>(readJson(pillFile).value(QStringLiteral("id")).toInteger());
        const int screenWidth = readJson(pillFile).value(QStringLiteral("screenWidth")).toInt();
        const int screenHeight = readJson(pillFile).value(QStringLiteral("screenHeight")).toInt();
        const QMargins margins = KiviPill::layerMargins(1.3, false, screenWidth);
        const QSize size = KiviPill::windowSize(1.3);
        QCOMPARE(margins, QMargins((screenWidth - 90) / 2, 0, 0, 5));
        std::unique_ptr<xcb_get_geometry_reply_t, decltype(&free)> geo(nullptr, &free);
        QTRY_VERIFY_WITH_TIMEOUT((geo.reset(geometry(connection, pillId)), geo != nullptr), 2000);
        QCOMPARE(int(geo->x), margins.left());
        QCOMPARE(int(geo->y), screenHeight - margins.bottom() - size.height());
        const int clicksBefore = readJson(targetFile).value(QStringLiteral("clicks")).toInt();
        clickAt(connection, root, geo->x + geo->width / 2, geo->y + geo->height / 2);
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetFile).value(QStringLiteral("clicks")).toInt() > clicksBefore, 3000);
    }
};

int main(int argc, char **argv) {
    if (argc >= 3 && qstrcmp(argv[1], "--x11-target") == 0)
        return runX11Target(argc, argv);
    if (argc >= 3 && qstrcmp(argv[1], "--x11-pill") == 0)
        return runX11Pill(argc, argv);
    if (argc >= 3 && qstrcmp(argv[1], "--wayland-target") == 0)
        return runWaylandTarget(argc, argv);
    if (argc >= 3 && qstrcmp(argv[1], "--wayland-pill") == 0)
        return runWaylandPill(argc, argv);
    if (argc >= 3 && qstrcmp(argv[1], "--follow") == 0)
        return runFollow(argc, argv);
    QApplication app(argc, argv);
    PillTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_pill_tests.moc"
