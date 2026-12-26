#include "desktop/pill/answer.h"
#include "desktop/pill/surface.h"

#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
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

#include <wayland-client.h>

#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xtest.h>

#include <cstring>
#include <cstdlib>
#include <memory>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
extern "C" {
#include "wlr-virtual-pointer-unstable-v1-client.h"
}
#pragma GCC diagnostic pop

namespace {

const QSize kDragSize(120, 48);
const int kEdgeGap = 8;
const QColor kCoverColor(0xD6, 0xE4, 0xF5);
const QColor kPillColor(0x0C, 0x0E, 0x0D);
const QColor kAnswerColor(0xC4, 0x4A, 0x2A);
const QRect kCapsule(20, 10, 80, 28);
const int kCapsuleRadius = 14;
const QRect kHotRegion(40, 16, 40, 16);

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
        wayland = qgetenv("WAYLAND_DISPLAY");
        display = qgetenv("DISPLAY");
        runtime = qgetenv("XDG_RUNTIME_DIR");
    }
    void restore() {
        qputenv("QT_QPA_PLATFORM", platform);
        qputenv("WAYLAND_DISPLAY", wayland);
        qputenv("DISPLAY", display);
        qputenv("XDG_RUNTIME_DIR", runtime);
    }
    QByteArray platform, wayland, display, runtime;
};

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

struct WaylandClicker;

struct SwaySession {
    QTemporaryDir dir;
    HeldProcess sway;
    QByteArray wayland;
    QString socket;
    QString error;
    std::unique_ptr<WaylandClicker> clicker;

    ~SwaySession();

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
        env.insert(QStringLiteral("WLR_HEADLESS_OUTPUTS"), QStringLiteral("1"));
        if (!writeFile(dir.filePath(QStringLiteral("sway.conf")), "default_border none\noutput * mode 1920x1080\n")) {
            error = QStringLiteral("sway.conf");
            return false;
        }
        sway.process().setProcessEnvironment(env);
        sway.process().setStandardOutputFile(dir.filePath(QStringLiteral("sway.log")));
        sway.process().setStandardErrorFile(dir.filePath(QStringLiteral("sway.err")));
        sway.process().start(QStringLiteral("sway"), {QStringLiteral("-c"), dir.filePath(QStringLiteral("sway.conf"))});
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

class SolidWindow : public QRasterWindow {
public:
    explicit SolidWindow(const QColor &color) : m_color(color) {
        QSurfaceFormat format = this->format();
        format.setAlphaBufferSize(8);
        setFormat(format);
    }
    int clicks() const { return m_clicks; }
    void setPublisher(const std::function<void()> &publish) { m_publish = publish; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(QRect(0, 0, width(), height()), m_color);
    }
    void mousePressEvent(QMouseEvent *event) override {
        ++m_clicks;
        if (m_publish)
            m_publish();
        QRasterWindow::mousePressEvent(event);
    }

private:
    QColor m_color;
    int m_clicks = 0;
    std::function<void()> m_publish;
};

class CoverWindow : public QRasterWindow {
public:
    explicit CoverWindow(const QString &path) : m_path(path) {}
    int clicks() const { return m_clicks; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(QRect(0, 0, width(), height()), kCoverColor);
    }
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
                                                    {QStringLiteral("clicks"), m_clicks},
                                                    {QStringLiteral("title"), title()}})
                                 .toJson());
    }
    QString m_path;
    int m_clicks = 0;
};

int runTarget(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const bool fullscreen = argc >= 4 && qstrcmp(argv[3], "fullscreen") == 0;
    CoverWindow window(QString::fromLocal8Bit(argv[2]));
    window.setTitle(QStringLiteral("kivi-target"));
    if (fullscreen)
        window.showFullScreen();
    else {
        window.setGeometry(0, 0, 1920, 1080);
        window.show();
    }
    return app.exec();
}

int runSurface(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QString statusPath = QString::fromLocal8Bit(argv[2]);
    const QString commandPath = QString::fromLocal8Bit(argv[3]);
    auto pill = kivi::desktop::makePillSurface();
    auto answer = kivi::desktop::makeAnswerSurface();
    QScreen *screen = QGuiApplication::primaryScreen();
    SolidWindow pillWindow(kPillColor);
    SolidWindow answerWindow(kAnswerColor);
    pillWindow.resize(kDragSize);
    pillWindow.setTitle(QStringLiteral("kivi-pill"));
    answerWindow.setTitle(QStringLiteral("kivi-answer"));
    if (!pill || !answer || !screen || !pill->attach(&pillWindow) || !answer->attach(&answerWindow)) {
        writeFile(statusPath, QJsonDocument(QJsonObject{{QStringLiteral("error"), QStringLiteral("no surface")},
                                                        {QStringLiteral("platform"), app.platformName()}})
                                  .toJson());
        return 2;
    }
    int seq = 0;
    int tick = 0;
    QRect capsule = kCapsule;
    int capsuleRadius = kCapsuleRadius;
    auto publish = [&] {
        const QRect area = screen->geometry();
        writeFile(statusPath,
                  QJsonDocument(QJsonObject{{QStringLiteral("seq"), seq},
                                            {QStringLiteral("tick"), tick},
                                            {QStringLiteral("platform"), app.platformName()},
                                            {QStringLiteral("screenX"), area.x()},
                                            {QStringLiteral("screenY"), area.y()},
                                            {QStringLiteral("screenWidth"), area.width()},
                                            {QStringLiteral("screenHeight"), area.height()},
                                            {QStringLiteral("dpr"), screen->devicePixelRatio()},
                                            {QStringLiteral("pillId"), static_cast<qint64>(pillWindow.winId())},
                                            {QStringLiteral("pillX"), pillWindow.x()},
                                            {QStringLiteral("pillY"), pillWindow.y()},
                                            {QStringLiteral("pillW"), pillWindow.width()},
                                            {QStringLiteral("pillH"), pillWindow.height()},
                                            {QStringLiteral("pillClicks"), pillWindow.clicks()},
                                            {QStringLiteral("answerId"), static_cast<qint64>(answerWindow.winId())},
                                            {QStringLiteral("answerX"), answerWindow.x()},
                                            {QStringLiteral("answerY"), answerWindow.y()},
                                            {QStringLiteral("answerW"), answerWindow.width()},
                                            {QStringLiteral("answerH"), answerWindow.height()},
                                            {QStringLiteral("answerClicks"), answerWindow.clicks()}})
                      .toJson());
    };
    pillWindow.setPublisher(publish);
    answerWindow.setPublisher(publish);
    auto edgeMargins = [&](bool top) {
        const int left = (screen->geometry().width() - kDragSize.width()) / 2;
        return top ? QMargins(left, kEdgeGap, 0, 0) : QMargins(left, 0, 0, kEdgeGap);
    };
    auto apply = [&] {
        const QStringList parts = QString::fromUtf8(readFile(commandPath)).trimmed().split(QLatin1Char(' '),
                                                                                           Qt::SkipEmptyParts);
        if (parts.size() < 2)
            return;
        bool ok = false;
        const int next = parts.at(0).toInt(&ok);
        if (!ok || next == seq)
            return;
        seq = next;
        const QString who = parts.at(1);
        const QString verb = parts.size() > 2 ? parts.at(2) : QString();
        auto number = [&](int index) { return parts.size() > index ? parts.at(index).toInt() : 0; };
        if (who == QLatin1String("pill") && verb == QLatin1String("place")) {
            const bool top = number(3) != 0 || parts.size() < 4 || parts.at(3) != QLatin1String("bottom");
            pill->place(screen, parts.size() < 4 || parts.at(3) != QLatin1String("bottom"), kDragSize,
                        edgeMargins(top));
        } else if (who == QLatin1String("pill") && verb == QLatin1String("move")) {
            pill->moveTo(screen, QPoint(number(3), number(4)));
        } else if (who == QLatin1String("pill") && verb == QLatin1String("input")) {
            if (parts.size() > 3 && parts.at(3) == QLatin1String("clear"))
                pill->setInputRegion({});
            else
                pill->setInputRegion(QRect(number(3), number(4), number(5), number(6)));
        } else if (who == QLatin1String("pill") && verb == QLatin1String("capsule")) {
            if (parts.size() > 3 && parts.at(3) == QLatin1String("hide")) {
                pill->setCapsule(capsule, capsuleRadius, false);
            } else {
                capsule = QRect(number(3), number(4), number(5), number(6));
                capsuleRadius = number(7);
                pill->setCapsule(capsule, capsuleRadius, true);
            }
        } else if (who == QLatin1String("answer") && verb == QLatin1String("move")) {
            answerWindow.resize(number(5), number(6));
            answer->moveTo(screen, QPoint(number(3), number(4)));
        } else if (who == QLatin1String("answer") && verb == QLatin1String("resize")) {
            answerWindow.resize(number(3), number(4));
        } else if (who == QLatin1String("answer") && verb == QLatin1String("keyboard")) {
            answer->setKeyboard(parts.size() > 3 && parts.at(3) == QLatin1String("on"));
        }
        publish();
    };
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &app, apply);
    poll.start(40);
    QTimer clock;
    QObject::connect(&clock, &QTimer::timeout, &app, [&] {
        ++tick;
        publish();
    });
    clock.start(80);
    publish();
    return app.exec();
}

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

int inputRectangles(xcb_connection_t *connection, xcb_window_t window) {
    xcb_shape_get_rectangles_reply_t *reply = xcb_shape_get_rectangles_reply(
        connection, xcb_shape_get_rectangles(connection, window, XCB_SHAPE_SK_INPUT), nullptr);
    if (!reply)
        return -1;
    const int count = xcb_shape_get_rectangles_rectangles_length(reply);
    free(reply);
    return count;
}

QImage grabRoot(xcb_connection_t *connection, xcb_window_t root) {
    xcb_get_geometry_reply_t *geo = xcb_get_geometry_reply(connection, xcb_get_geometry(connection, root), nullptr);
    if (!geo)
        return {};
    const int width = geo->width;
    const int height = geo->height;
    const int depth = geo->depth;
    free(geo);
    xcb_get_image_reply_t *reply = xcb_get_image_reply(
        connection, xcb_get_image(connection, XCB_IMAGE_FORMAT_Z_PIXMAP, root, 0, 0, width, height, ~0), nullptr);
    if (!reply)
        return {};
    const uint8_t *data = xcb_get_image_data(reply);
    const int length = xcb_get_image_data_length(reply);
    QImage image;
    if (depth == 24 && length >= width * height * 4) {
        image = QImage(width, height, QImage::Format_RGB32);
        memcpy(image.bits(), data, size_t(width) * size_t(height) * 4);
    }
    free(reply);
    return image;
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
    *found = QStringLiteral("none");
    return false;
}

bool swayCommand(const SwaySession &session, const QStringList &args, QString *error) {
    QProcess process;
    process.setProcessEnvironment(session.helperEnv());
    process.start(QStringLiteral("swaymsg"), args);
    if (!process.waitForFinished(3000)) {
        if (error)
            *error = QStringLiteral("swaymsg timed out");
        return false;
    }
    if (process.exitCode() != 0 && error)
        *error = QString::fromUtf8(process.readAllStandardError() + process.readAllStandardOutput());
    return process.exitCode() == 0;
}

bool grabSway(const SwaySession &session, const QString &path, QString *error) {
    QProcess process;
    process.setProcessEnvironment(session.helperEnv());
    process.start(QStringLiteral("grim"), {path});
    if (!process.waitForFinished(4000) || process.exitCode() != 0) {
        if (error)
            *error = QString::fromUtf8(process.readAllStandardError());
        return false;
    }
    return QFile::exists(path);
}

struct WaylandClicker {
    struct Bind {
        zwlr_virtual_pointer_manager_v1 *manager = nullptr;
        wl_seat *seat = nullptr;
        wl_output *output = nullptr;
        uint32_t managerVersion = 0;
    };

    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    Bind bound;
    zwlr_virtual_pointer_v1 *pointer = nullptr;
    QString error;
    bool ready = false;

    ~WaylandClicker() {
        if (pointer)
            zwlr_virtual_pointer_v1_destroy(pointer);
        if (bound.manager)
            zwlr_virtual_pointer_manager_v1_destroy(bound.manager);
        if (bound.seat)
            wl_seat_destroy(bound.seat);
        if (bound.output)
            wl_output_destroy(bound.output);
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }

    bool ensure(const SwaySession &session) {
        if (ready)
            return true;
        EnvGuard guard;
        qputenv("XDG_RUNTIME_DIR", session.dir.filePath(QStringLiteral("runtime")).toUtf8());
        qputenv("WAYLAND_DISPLAY", session.wayland);
        display = wl_display_connect(nullptr);
        if (!display) {
            error = QStringLiteral("wayland connect");
            return false;
        }
        registry = wl_display_get_registry(display);
        static const wl_registry_listener listener{
            [](void *data, wl_registry *source, uint32_t name, const char *interface, uint32_t version) {
                auto *bind = static_cast<Bind *>(data);
                if (strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0) {
                    bind->managerVersion = version;
                    bind->manager = static_cast<zwlr_virtual_pointer_manager_v1 *>(wl_registry_bind(
                        source, name, &zwlr_virtual_pointer_manager_v1_interface, std::min(version, 2u)));
                } else if (strcmp(interface, wl_seat_interface.name) == 0 && !bind->seat) {
                    bind->seat = static_cast<wl_seat *>(wl_registry_bind(source, name, &wl_seat_interface, 1));
                } else if (strcmp(interface, wl_output_interface.name) == 0 && !bind->output) {
                    bind->output = static_cast<wl_output *>(wl_registry_bind(source, name, &wl_output_interface, 1));
                }
            },
            [](void *, wl_registry *, uint32_t) {},
        };
        wl_registry_add_listener(registry, &listener, &bound);
        wl_display_roundtrip(display);
        if (!bound.manager || !bound.seat) {
            error = QStringLiteral("no virtual pointer");
            return false;
        }
        // Absolute motion is ignored until the device is mapped to an output.
        pointer = bound.managerVersion >= 2
                      ? zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(bound.manager, bound.seat,
                                                                                           bound.output)
                      : zwlr_virtual_pointer_manager_v1_create_virtual_pointer(bound.manager, bound.seat);
        wl_display_roundtrip(display);
        ready = true;
        return true;
    }

    void click(int x, int y) {
        zwlr_virtual_pointer_v1_motion_absolute(pointer, 0, uint32_t(x), uint32_t(y), 1920, 1080);
        zwlr_virtual_pointer_v1_frame(pointer);
        wl_display_roundtrip(display);
        zwlr_virtual_pointer_v1_button(pointer, 1, 0x110, 1);
        zwlr_virtual_pointer_v1_frame(pointer);
        wl_display_roundtrip(display);
        zwlr_virtual_pointer_v1_button(pointer, 2, 0x110, 0);
        zwlr_virtual_pointer_v1_frame(pointer);
        wl_display_roundtrip(display);
    }
};

SwaySession::~SwaySession() = default;

QString clickSway(SwaySession &session, int x, int y) {
    if (!session.clicker)
        session.clicker = std::make_unique<WaylandClicker>();
    if (!session.clicker->ensure(session))
        return session.clicker->error;
    session.clicker->click(x, y);
    return {};
}

bool nearColor(const QColor &pixel, const QColor &expected) {
    return qAbs(pixel.red() - expected.red()) <= 12 && qAbs(pixel.green() - expected.green()) <= 12
           && qAbs(pixel.blue() - expected.blue()) <= 12;
}

QPoint scaledPoint(const QImage &image, const QJsonObject &status, const QPoint &logical) {
    const int screenWidth = status.value(QStringLiteral("screenWidth")).toInt();
    const int screenHeight = status.value(QStringLiteral("screenHeight")).toInt();
    const double scaleX = screenWidth > 0 ? double(image.width()) / screenWidth : 1.0;
    const double scaleY = screenHeight > 0 ? double(image.height()) / screenHeight : 1.0;
    return QPoint(qRound(logical.x() * scaleX), qRound(logical.y() * scaleY));
}

int sendCommand(const QString &path, int seq, const QString &command) {
    const int next = seq + 1;
    writeFile(path, QStringLiteral("%1 %2\n").arg(next).arg(command).toUtf8());
    return next;
}

} // namespace

class SurfaceTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        qunsetenv("SWAYSOCK");
    }

    void offscreenHasNoAnswerSurface() { QVERIFY(!kivi::desktop::makeAnswerSurface()); }

    void x11PillMovesThenPlaceReturnsToTheEdge() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        QVERIFY2(!xcb_connection_has_error(connection), "Xvfb connection");
        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("platform")).toString() == QLatin1String("xcb"),
                                 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        const QJsonObject placed = readJson(statusPath);
        const int screenX = placed.value(QStringLiteral("screenX")).toInt();
        const int screenY = placed.value(QStringLiteral("screenY")).toInt();
        const int edgeX = screenX + (placed.value(QStringLiteral("screenWidth")).toInt() - kDragSize.width()) / 2;
        const int edgeY = screenY + kEdgeGap;
        expectX11Geometry(connection, windowId(placed, QStringLiteral("pillId")), edgeX, edgeY, kDragSize);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 80 140")), qPrintable(m_shotDetail));
        expectX11Geometry(connection, windowId(readJson(statusPath), QStringLiteral("pillId")), screenX + 80,
                          screenY + 140, kDragSize);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        expectX11Geometry(connection, windowId(readJson(statusPath), QStringLiteral("pillId")), edgeX, edgeY, kDragSize);
        Q_UNUSED(seq);
        xcb_disconnect(connection);
    }

    void x11PillInputRegionTakesOnlyThoseClicks() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        const xcb_window_t root = rootWindow(connection);
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("id")).toInteger() > 0, 8000);

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 80 40")), qPrintable(m_shotDetail));
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill input 40 16 40 16")), qPrintable(m_shotDetail));
        const auto pillId = windowId(readJson(statusPath), QStringLiteral("pillId"));
        QTRY_COMPARE_WITH_TIMEOUT(inputRectangles(connection, pillId), 1, 3000);
        expectClick(connection, root, targetPath, statusPath, QPoint(80 + 60, 40 + 24), true);
        expectClick(connection, root, targetPath, statusPath, QPoint(80 + 4, 40 + 4), false);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        const QJsonObject edge = readJson(statusPath);
        const int edgeX = edge.value(QStringLiteral("screenX")).toInt()
                          + (edge.value(QStringLiteral("screenWidth")).toInt() - kDragSize.width()) / 2;
        const int edgeY = edge.value(QStringLiteral("screenY")).toInt() + kEdgeGap;
        expectX11Geometry(connection, pillId, edgeX, edgeY, kDragSize);
        QCOMPARE(inputRectangles(connection, pillId), 1);
        expectClick(connection, root, targetPath, statusPath, QPoint(edgeX + 60, edgeY + 24), true);
        expectClick(connection, root, targetPath, statusPath, QPoint(edgeX + 4, edgeY + 4), false);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill input clear")), qPrintable(m_shotDetail));
        QCOMPARE(inputRectangles(connection, pillId), 0);
        expectClick(connection, root, targetPath, statusPath, QPoint(edgeX + 60, edgeY + 24), false);
        Q_UNUSED(seq);
        xcb_disconnect(connection);
    }

    void x11PillCapsuleAndInputRegionSurviveADrag() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        const xcb_window_t root = rootWindow(connection);
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, true, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const auto targetId = static_cast<xcb_window_t>(readJson(targetPath).value(QStringLiteral("id")).toInteger());

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        QVERIFY2(commandAck(commandPath, statusPath, &seq,
                            QStringLiteral("pill capsule %1 %2 %3 %4 %5")
                                .arg(kCapsule.x())
                                .arg(kCapsule.y())
                                .arg(kCapsule.width())
                                .arg(kCapsule.height())
                                .arg(kCapsuleRadius)),
                 qPrintable(m_shotDetail));
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill input 40 16 40 16")), qPrintable(m_shotDetail));
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 80 140")), qPrintable(m_shotDetail));
        const auto pillId = windowId(readJson(statusPath), QStringLiteral("pillId"));
        expectCornerClipped(connection, root, QPoint(80, 140));
        expectClick(connection, root, targetPath, statusPath, QPoint(80 + 60, 140 + 24), true);
        expectClick(connection, root, targetPath, statusPath, QPoint(80 + 4, 140 + 4), false);

        const uint32_t below = XCB_STACK_MODE_BELOW;
        xcb_configure_window(connection, pillId, XCB_CONFIG_WINDOW_STACK_MODE, &below);
        xcb_flush(connection);
        QTRY_VERIFY_WITH_TIMEOUT(stackingIndex(connection, root, pillId)
                                     > stackingIndex(connection, root, topLevel(connection, targetId, root)),
                                 3000);
        expectCornerClipped(connection, root, QPoint(80, 140));
        QCOMPARE(inputRectangles(connection, pillId), 1);
        expectClick(connection, root, targetPath, statusPath, QPoint(80 + 60, 140 + 24), true);
        Q_UNUSED(seq);
        xcb_disconnect(connection);
    }

    void x11AnswerClickKeepsFocusAndReturnsIt() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        const xcb_window_t root = rootWindow(connection);
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const auto targetId = static_cast<xcb_window_t>(readJson(targetPath).value(QStringLiteral("id")).toInteger());
        xcb_set_input_focus(connection, XCB_INPUT_FOCUS_POINTER_ROOT, targetId, XCB_CURRENT_TIME);
        xcb_flush(connection);
        QTRY_COMPARE_WITH_TIMEOUT(inputFocus(connection), targetId, 3000);
        const xcb_window_t held = inputFocus(connection);

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer move 100 80 200 80")), qPrintable(m_shotDetail));
        const auto answerId = windowId(readJson(statusPath), QStringLiteral("answerId"));
        QCOMPARE(inputFocus(connection), held);
        expectAnswerClick(connection, root, targetPath, statusPath, QPoint(200, 120));
        QCOMPARE(inputFocus(connection), held);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer keyboard on")), qPrintable(m_shotDetail));
        QTRY_COMPARE_WITH_TIMEOUT(inputFocus(connection), answerId, 3000);
        expectAnswerClick(connection, root, targetPath, statusPath, QPoint(200, 120));
        QCOMPARE(inputFocus(connection), answerId);

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer keyboard off")), qPrintable(m_shotDetail));
        QTRY_COMPARE_WITH_TIMEOUT(inputFocus(connection), held, 3000);
        Q_UNUSED(seq);
        xcb_disconnect(connection);
    }

    void x11AnswerStaysAboveFullscreenAndFollowsSize() {
        requireTool(missingTool({QStringLiteral("Xvfb"), QStringLiteral("openbox")}));
        X11Session session;
        QVERIFY2(session.start(), qPrintable(session.error));
        xcb_connection_t *connection = connectDisplay(session.display);
        const xcb_window_t root = rootWindow(connection);
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, true, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("id")).toInteger() > 0, 8000);
        const auto targetId = static_cast<xcb_window_t>(readJson(targetPath).value(QStringLiteral("id")).toInteger());

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer move 100 80 200 80")), qPrintable(m_shotDetail));
        const auto answerId = windowId(readJson(statusPath), QStringLiteral("answerId"));
        QTRY_VERIFY_WITH_TIMEOUT(stackingIndex(connection, root, answerId)
                                     > stackingIndex(connection, root, topLevel(connection, targetId, root)),
                                 3000);
        expectX11Geometry(connection, answerId, 100, 80, QSize(200, 80));
        const QImage shot = grabRoot(connection, root);
        QVERIFY(shot.rect().contains(180, 110));
        QVERIFY(nearColor(shot.pixelColor(180, 110), kAnswerColor));
        QVERIFY(nearColor(shot.pixelColor(8, 8), kCoverColor));

        const int tick = readJson(statusPath).value(QStringLiteral("tick")).toInt();
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer resize 420 160")), qPrintable(m_shotDetail));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("tick")).toInt() > tick
                                     && readJson(statusPath).value(QStringLiteral("answerW")).toInt() == 420
                                     && readJson(statusPath).value(QStringLiteral("answerH")).toInt() == 160,
                                 3000);
        expectX11Geometry(connection, answerId, 100, 80, QSize(420, 160));
        Q_UNUSED(seq);
        xcb_disconnect(connection);
    }

    void swayPillMovesThenPlaceReturnsToTheEdge() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg"), QStringLiteral("grim")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("title")).toString() == QLatin1String("kivi-target"),
                                 8000);
        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        const QString logPath = session.dir.filePath(QStringLiteral("surface.err"));
        HeldProcess helper;
        QProcessEnvironment env = session.helperEnv();
        env.insert(QStringLiteral("WAYLAND_DEBUG"), QStringLiteral("1"));
        startHelper(env, helper, statusPath, commandPath, logPath);
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("platform")).toString()
                                     == QLatin1String("wayland"),
                                 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        const QJsonObject placed = readJson(statusPath);
        const int edgeX = (placed.value(QStringLiteral("screenWidth")).toInt() - kDragSize.width()) / 2;
        QVERIFY2(swayShows(session, statusPath, QPoint(edgeX + 60, kEdgeGap + 24), kPillColor),
                 qPrintable(m_shotDetail));

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 80 140")), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(80 + 60, 140 + 24), kPillColor), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(edgeX + 60, kEdgeGap + 24), kCoverColor), qPrintable(m_shotDetail));

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill place top")), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(edgeX + 60, kEdgeGap + 24), kPillColor), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(80 + 60, 140 + 24), kCoverColor), qPrintable(m_shotDetail));
        Q_UNUSED(seq);
    }

    void swayPillInputRegionTakesOnlyThoseClicks() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg"), QStringLiteral("grim")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).contains(QStringLiteral("title")), 8000);
        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        HeldProcess helper;
        startHelper(session.helperEnv(), helper, statusPath, commandPath, session.dir.filePath(QStringLiteral("surface.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 80 40")), qPrintable(m_shotDetail));
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill input 40 16 40 16")), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(80 + 60, 40 + 24), kPillColor), qPrintable(m_shotDetail));
        expectSwayClick(session, targetPath, statusPath, QPoint(80 + 60, 40 + 24), true);
        expectSwayClick(session, targetPath, statusPath, QPoint(80 + 4, 40 + 4), false);
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("pill move 200 90")), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(200 + 60, 90 + 24), kPillColor), qPrintable(m_shotDetail));
        expectSwayClick(session, targetPath, statusPath, QPoint(200 + 60, 90 + 24), true);
        expectSwayClick(session, targetPath, statusPath, QPoint(200 + 4, 90 + 4), false);
        Q_UNUSED(seq);
    }

    void swayAnswerClickKeepsFocusAndReturnsIt() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg"), QStringLiteral("grim")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("title")).toString() == QLatin1String("kivi-target"),
                                 8000);
        QString focused;
        QTRY_VERIFY_WITH_TIMEOUT(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), 8000);

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        const QString logPath = session.dir.filePath(QStringLiteral("surface.err"));
        HeldProcess helper;
        QProcessEnvironment env = session.helperEnv();
        env.insert(QStringLiteral("WAYLAND_DEBUG"), QStringLiteral("1"));
        startHelper(env, helper, statusPath, commandPath, logPath);
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer move 100 80 200 80")), qPrintable(m_shotDetail));
        QVERIFY2(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused));
        QVERIFY2(swayShows(session, statusPath, QPoint(180, 120), kAnswerColor), qPrintable(m_shotDetail));
        expectSwayClick(session, targetPath, statusPath, QPoint(180, 120), false, true);
        QVERIFY2(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused));

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer keyboard on")), qPrintable(m_shotDetail));
        QTRY_VERIFY2_WITH_TIMEOUT(!focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused),
                                  5000);
        expectSwayClick(session, targetPath, statusPath, QPoint(180, 120), false, true);
        QVERIFY2(!focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused));

        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer keyboard off")), qPrintable(m_shotDetail));
        QTRY_VERIFY2_WITH_TIMEOUT(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused),
                                  5000);
        Q_UNUSED(seq);
    }

    void swayAnswerStaysAboveFullscreenAndFollowsSize() {
        requireTool(missingTool({QStringLiteral("sway"), QStringLiteral("swaymsg"), QStringLiteral("grim")}));
        SwaySession session;
        QVERIFY2(session.start(), qPrintable(session.error));
        const QString targetPath = session.dir.filePath(QStringLiteral("target.json"));
        HeldProcess target;
        startTarget(session.helperEnv(), target, targetPath, false, session.dir.filePath(QStringLiteral("target.err")));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("title")).toString() == QLatin1String("kivi-target"),
                                 8000);
        QString focused;
        QTRY_VERIFY_WITH_TIMEOUT(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), 8000);
        QString commandError;
        QVERIFY2(swayCommand(session,
                             {QStringLiteral("[title=\"kivi-target\"]"), QStringLiteral("fullscreen"),
                              QStringLiteral("enable")},
                             &commandError),
                 qPrintable(commandError));
        QTRY_VERIFY_WITH_TIMEOUT(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), 8000);

        const QString statusPath = session.dir.filePath(QStringLiteral("surface.json"));
        const QString commandPath = session.dir.filePath(QStringLiteral("surface.cmd"));
        const QString logPath = session.dir.filePath(QStringLiteral("surface.err"));
        HeldProcess helper;
        QProcessEnvironment env = session.helperEnv();
        env.insert(QStringLiteral("WAYLAND_DEBUG"), QStringLiteral("1"));
        startHelper(env, helper, statusPath, commandPath, logPath);
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).contains(QStringLiteral("platform")), 8000);
        int seq = 0;
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer move 100 80 200 80")), qPrintable(m_shotDetail));
        QVERIFY2(focusedNameIs(session, QStringLiteral("kivi-target"), &focused), qPrintable(focused));
        QVERIFY2(swayShows(session, statusPath, QPoint(180, 110), kAnswerColor), qPrintable(m_shotDetail));
        QVERIFY2(swayShows(session, statusPath, QPoint(8, 8), kCoverColor), qPrintable(m_shotDetail));

        const int tick = readJson(statusPath).value(QStringLiteral("tick")).toInt();
        QVERIFY2(commandAck(commandPath, statusPath, &seq, QStringLiteral("answer resize 420 160")), qPrintable(m_shotDetail));
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("tick")).toInt() > tick
                                     && readJson(statusPath).value(QStringLiteral("answerW")).toInt() == 420
                                     && readJson(statusPath).value(QStringLiteral("answerH")).toInt() == 160,
                                 3000);
        QTRY_VERIFY2_WITH_TIMEOUT(readFile(logPath).contains("set_size(420, 160)"),
                                  readFile(logPath).right(1500).constData(), 5000);
        QVERIFY2(swayShows(session, statusPath, QPoint(100 + 400, 80 + 140), kAnswerColor), qPrintable(m_shotDetail));
        Q_UNUSED(seq);
    }

private:
    QString m_shotDetail;

    void startHelper(const QProcessEnvironment &env, HeldProcess &helper, const QString &statusPath,
                     const QString &commandPath, const QString &logPath) {
        helper.process().setProcessEnvironment(env);
        helper.process().setStandardErrorFile(logPath);
        helper.process().start(QCoreApplication::applicationFilePath(),
                               {QStringLiteral("--surface"), statusPath, commandPath});
    }

    void startTarget(const QProcessEnvironment &env, HeldProcess &target, const QString &statusPath, bool fullscreen,
                     const QString &logPath) {
        target.process().setProcessEnvironment(env);
        target.process().setStandardErrorFile(logPath);
        target.process().start(QCoreApplication::applicationFilePath(),
                               {QStringLiteral("--target"), statusPath,
                                fullscreen ? QStringLiteral("fullscreen") : QStringLiteral("normal")});
    }

    bool commandAck(const QString &commandPath, const QString &statusPath, int *seq, const QString &command) {
        const int next = sendCommand(commandPath, *seq, command);
        for (int i = 0; i < 200; ++i) {
            const QJsonObject status = readJson(statusPath);
            if (status.value(QStringLiteral("seq")).toInt() == next) {
                if (status.contains(QStringLiteral("error"))) {
                    m_shotDetail = status.value(QStringLiteral("error")).toString();
                    return false;
                }
                *seq = next;
                return true;
            }
            QTest::qWait(40);
        }
        const QString logPath = QFileInfo(statusPath).dir().filePath(QStringLiteral("surface.err"));
        m_shotDetail = QStringLiteral("no ack for %1\n%2")
                           .arg(command, QString::fromUtf8(readFile(logPath).right(2000)));
        return false;
    }

    xcb_window_t windowId(const QJsonObject &status, const QString &key) const {
        return static_cast<xcb_window_t>(status.value(key).toInteger());
    }

    void expectX11Geometry(xcb_connection_t *connection, xcb_window_t window, int x, int y, const QSize &size) {
        std::unique_ptr<xcb_get_geometry_reply_t, decltype(&free)> geo(nullptr, &free);
        QTRY_VERIFY_WITH_TIMEOUT((geo.reset(geometry(connection, window)),
                                  geo && geo->x == x && geo->y == y && geo->width == size.width()
                                      && geo->height == size.height()),
                                 3000);
    }

    void expectClick(xcb_connection_t *connection, xcb_window_t root, const QString &targetPath,
                     const QString &statusPath, const QPoint &at, bool hitsPill) {
        const int pillBefore = readJson(statusPath).value(QStringLiteral("pillClicks")).toInt();
        const int targetBefore = readJson(targetPath).value(QStringLiteral("clicks")).toInt();
        clickAt(connection, root, at.x(), at.y());
        if (hitsPill) {
            QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("pillClicks")).toInt() > pillBefore, 3000);
            QCOMPARE(readJson(targetPath).value(QStringLiteral("clicks")).toInt(), targetBefore);
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(readJson(targetPath).value(QStringLiteral("clicks")).toInt() > targetBefore, 3000);
            QCOMPARE(readJson(statusPath).value(QStringLiteral("pillClicks")).toInt(), pillBefore);
        }
    }

    void expectAnswerClick(xcb_connection_t *connection, xcb_window_t root, const QString &targetPath,
                           const QString &statusPath, const QPoint &at) {
        const int answerBefore = readJson(statusPath).value(QStringLiteral("answerClicks")).toInt();
        const int targetBefore = readJson(targetPath).value(QStringLiteral("clicks")).toInt();
        clickAt(connection, root, at.x(), at.y());
        QTRY_VERIFY_WITH_TIMEOUT(readJson(statusPath).value(QStringLiteral("answerClicks")).toInt() > answerBefore, 3000);
        QCOMPARE(readJson(targetPath).value(QStringLiteral("clicks")).toInt(), targetBefore);
    }

    void expectCornerClipped(xcb_connection_t *connection, xcb_window_t root, const QPoint &origin) {
        QString detail;
        auto clipped = [&] {
            const QImage shot = grabRoot(connection, root);
            if (shot.isNull() || !shot.rect().contains(origin) || !shot.rect().contains(origin + QPoint(60, 24))) {
                detail = QStringLiteral("no grab");
                return false;
            }
            const QColor corner = shot.pixelColor(origin);
            const QColor body = shot.pixelColor(origin + QPoint(60, 24));
            detail = QStringLiteral("corner %1 body %2").arg(corner.name(), body.name());
            return nearColor(corner, kCoverColor) && nearColor(body, kPillColor);
        };
        QTRY_VERIFY2_WITH_TIMEOUT(clipped(), qPrintable(detail), 3000);
    }

    bool swayShows(const SwaySession &session, const QString &statusPath, const QPoint &logical, const QColor &color) {
        const QString shot = session.dir.filePath(QStringLiteral("shot.png"));
        QString error;
        if (!grabSway(session, shot, &error)) {
            m_shotDetail = error;
            return false;
        }
        const QImage image(shot);
        const QPoint point = scaledPoint(image, readJson(statusPath), logical);
        if (!image.rect().contains(point)) {
            m_shotDetail = QStringLiteral("outside %1,%2").arg(point.x()).arg(point.y());
            return false;
        }
        const QColor pixel = image.pixelColor(point);
        m_shotDetail = QStringLiteral("%1 at %2,%3 want %4").arg(pixel.name()).arg(point.x()).arg(point.y()).arg(color.name());
        return nearColor(pixel, color);
    }

    void expectSwayClick(SwaySession &session, const QString &targetPath, const QString &statusPath, const QPoint &at,
                         bool hitsPill, bool hitsAnswer = false) {
        const int pillBefore = readJson(statusPath).value(QStringLiteral("pillClicks")).toInt();
        const int answerBefore = readJson(statusPath).value(QStringLiteral("answerClicks")).toInt();
        const int targetBefore = readJson(targetPath).value(QStringLiteral("clicks")).toInt();
        auto landed = [&] {
            const int pillClicks = readJson(statusPath).value(QStringLiteral("pillClicks")).toInt();
            const int answerClicks = readJson(statusPath).value(QStringLiteral("answerClicks")).toInt();
            const int targetClicks = readJson(targetPath).value(QStringLiteral("clicks")).toInt();
            if (hitsPill)
                return pillClicks > pillBefore && targetClicks == targetBefore;
            if (hitsAnswer)
                return answerClicks > answerBefore && targetClicks == targetBefore;
            return targetClicks > targetBefore && pillClicks == pillBefore;
        };
        // The seat has no pointer until this client adds one. Clicks sent before the app binds it are dropped.
        QString error;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000 && !landed()) {
            error = clickSway(session, at.x(), at.y());
            if (!error.isEmpty())
                break;
            QTest::qWait(40);
        }
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const char *missed = hitsAnswer ? "answer missed the click"
                                        : hitsPill ? "pill missed the click" : "click did not pass through";
        QVERIFY2(landed(), missed);
    }
};

int main(int argc, char **argv) {
    if (argc >= 3 && qstrcmp(argv[1], "--target") == 0)
        return runTarget(argc, argv);
    if (argc >= 4 && qstrcmp(argv[1], "--surface") == 0)
        return runSurface(argc, argv);
    QApplication app(argc, argv);
    SurfaceTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_surface_tests.moc"
