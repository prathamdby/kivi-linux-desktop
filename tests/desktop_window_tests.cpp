// Window trackers and the rules for which windows Kivi may type into.

#include "desktop/targets.h"
#include "desktop/wayland/connection.h"
#include "desktop/wayland/toplevel.h"
#include "desktop/window/compositors.h"
#include "desktop/window/sway_ipc.h"
#include "desktop/x11/connection.h"
#include "desktop/x11/window.h"
#include "support/private_bus.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <xcb/xcb.h>

#include <atomic>
#include <functional>
#include <memory>

using namespace kivi::desktop;

namespace {

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QString missingTool(std::initializer_list<const char *> names) {
    for (const char *name : names) {
        if (QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty())
            return QString::fromLatin1(name);
    }
    return {};
}

// QSKIP returns from the calling test, so this has to be a macro.
#define SKIP_IF_MISSING(...)                                                                                           \
    do {                                                                                                               \
        const QString missing = missingTool({__VA_ARGS__});                                                            \
        if (!missing.isEmpty()) {                                                                                      \
            const QByteArray message = QStringLiteral("missing %1").arg(missing).toUtf8();                             \
            if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))                                                        \
                QFAIL(message.constData());                                                                            \
            QSKIP(message.constData());                                                                                \
        }                                                                                                              \
    } while (0)

bool waitUntil(const std::function<bool()> &done, int timeoutMs) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < timeoutMs) {
        if (done())
            return true;
        QTest::qWait(50);
    }
    return done();
}

void stopProcess(QProcess *process) {
    if (!process || process->state() == QProcess::NotRunning)
        return;
    process->terminate();
    if (!process->waitForFinished(2000))
        process->kill();
    process->waitForFinished(1000);
}

FocusedWindow window(const QString &appId, const QString &title = {}, const QString &id = {}, qint64 pid = 0) {
    return FocusedWindow{appId, title, id, pid};
}

// The refusal lists in src/desktop/platform.cpp. A class the old code refused
// must still be refused.
const QStringList kOldTerminals{
    "kitty",   "alacritty",      "foot",         "wezterm",   "ghostty",    "xterm",
    "konsole", "gnome-terminal", "org.gnome.terminal",        "termite",    "st-256color",
    "urxvt",   "rxvt",           "tilix",        "sakura",    "terminator", "tabby",
    "console", "ptyxis",         "xfce4-terminal",            "qterminal",  "lxterminal",
    "mate-terminal",             "guake",        "tilda",     "yakuake",    "kgx",
    "blackbox",                  "io.elementary.terminal",    "terminal",
};

const QStringList kOldSensitiveApps{
    "keepass",   "bitwarden",        "1password",       "lastpass",     "protonpass",   "dashlane",
    "enpass",    "seahorse",         "kwallet",         "gnome-keyring", "pinentry",    "polkit",
    "hyprlock",  "swaylock",         "gtklock",         "i3lock",       "xscreensaver",
    "gnome-screensaver",             "xfce4-screensaver",              "remmina",      "freerdp",
    "virt-viewer", "virt-manager",   "looking-glass",   "gnucash",      "homebank",
};

const QStringList kOldSensitiveTitles{
    "password",        "passphrase",     "pin entry",        "unlock keyring",
    "private browsing", "private window", "incognito window", "credentials",
};

class I3Peer : public QObject {
    Q_OBJECT
public:
    QByteArray reply;
    int requests = 0;
    bool m_listening = false;
    bool listening() const { return m_listening; }

    explicit I3Peer(const QString &path) {
        m_listening = m_server.listen(path);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            QLocalSocket *socket = m_server.nextPendingConnection();
            connect(socket, &QLocalSocket::readyRead, socket, [this, socket] {
                m_buffer += socket->readAll();
                if (auto message = sway::take(m_buffer)) {
                    ++requests;
                    socket->write(sway::frame(message->first | 0x80000000u, reply));
                    socket->flush();
                }
            });
        });
    }

private:
    QLocalServer m_server;
    QByteArray m_buffer;
};

class KWinScripting : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public:
    QString scriptPath;
    QString plugin;
    int loads = 0;
    int unloads = 0;

    explicit KWinScripting(QObject *parent = nullptr) : QObject(parent) {}

public slots:
    int loadScript(const QString &filePath, const QString &pluginName) {
        scriptPath = filePath;
        plugin = pluginName;
        ++loads;
        return 7;
    }
    bool unloadScript(const QString &pluginName) {
        ++unloads;
        return pluginName == plugin;
    }
};

class KWinScript : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Script")
public:
    int runs = 0;
    std::function<void()> onRun;

public slots:
    void run() {
        ++runs;
        if (onRun)
            onRun();
    }
};

class GnomeShell : public QDBusVirtualObject {
    Q_OBJECT
public:
    QString id = QStringLiteral("41");
    QString appId = QStringLiteral("org.kde.konsole");
    QString title = QStringLiteral("shell");
    quint32 pid = 77;
    int calls = 0;
    QString path;
    QString interface;
    QString member;

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        ++calls;
        path = message.path();
        interface = message.interface();
        member = message.member();
        if (member != QLatin1String("GetFocusedWindow")) {
            connection.send(message.createErrorReply(QDBusError::UnknownMethod, member));
            return true;
        }
        QDBusMessage reply = message.createReply();
        reply << id << appId << title << pid;
        connection.send(reply);
        return true;
    }

    QString introspect(const QString &) const override {
        return QStringLiteral("<interface name='io.github.prathamdby.kivi.Shell'>"
                              "<method name='GetFocusedWindow'>"
                              "<arg name='id' type='s' direction='out'/>"
                              "<arg name='appId' type='s' direction='out'/>"
                              "<arg name='title' type='s' direction='out'/>"
                              "<arg name='pid' type='u' direction='out'/>"
                              "</method></interface>");
    }
};

class ScriptWindow : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString internalId MEMBER internalId)
    Q_PROPERTY(QString resourceClass MEMBER resourceClass)
    Q_PROPERTY(QString caption MEMBER caption NOTIFY captionChanged)
    Q_PROPERTY(int pid MEMBER pid)
public:
    QString internalId;
    QString resourceClass;
    QString caption;
    int pid = 0;
signals:
    void captionChanged();
};

class ScriptWorkspace : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *activeWindow READ activeWindow NOTIFY windowActivated)
public:
    QObject *active = nullptr;
    QObject *activeWindow() const { return active; }
    void activate(QObject *window) {
        active = window;
        emit windowActivated();
    }
signals:
    void windowActivated();
};

class ScriptCalls : public QObject {
    Q_OBJECT
public:
    struct Call {
        QString service, path, interface, method, id, appId, title;
        int pid = 0;
    };
    QList<Call> calls;
public slots:
    void record(const QString &service, const QString &path, const QString &interface, const QString &method,
                const QString &id, const QString &appId, const QString &title, int pid) {
        calls.append({service, path, interface, method, id, appId, title, pid});
    }
};

} // namespace

class DesktopWindowTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_root;
    QProcess m_bus;
    QProcess m_sway;
    QProcess m_xvfb;
    QProcess m_openbox;
    QString m_swaySocket;
    QString m_waylandName;
    QString m_xwaylandDisplay;
    QString m_x11Display;

    void isolate() {
        QVERIFY(m_root.isValid());
        const QString runtime = m_root.filePath(QStringLiteral("runtime"));
        QVERIFY(QDir().mkpath(runtime));
        QVERIFY(QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const char *name : {"home", "config", "data", "cache"})
            QVERIFY(QDir().mkpath(m_root.filePath(QLatin1String(name))));
        qputenv("HOME", m_root.filePath(QStringLiteral("home")).toUtf8());
        qputenv("XDG_CONFIG_HOME", m_root.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", m_root.filePath(QStringLiteral("data")).toUtf8());
        qputenv("XDG_CACHE_HOME", m_root.filePath(QStringLiteral("cache")).toUtf8());
        qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        qunsetenv("SWAYSOCK");
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        qunsetenv("XDG_CURRENT_DESKTOP");
    }

    void startBus() {
        const QString socket = m_root.filePath(QStringLiteral("bus"));
        const QString address = QStringLiteral("unix:path=%1").arg(socket);
        m_bus.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_bus.start(QStringLiteral("dbus-daemon"),
                    support::privateBusArguments(m_root.path()) << QStringLiteral("--address=") + address);
        QVERIFY2(m_bus.waitForStarted(3000), "dbus-daemon did not start");
        QTRY_VERIFY(QFile::exists(socket));
        qputenv("DBUS_SESSION_BUS_ADDRESS", address.toUtf8());
    }

    bool startSway() {
        if (m_sway.state() != QProcess::NotRunning)
            return true;
        const QString displayFile = m_root.filePath(QStringLiteral("xwayland-display"));
        const QString waylandFile = m_root.filePath(QStringLiteral("wayland-name"));
        if (!writeFile(m_root.filePath(QStringLiteral("sway.conf")),
                       "xwayland enable\nexec echo \"$DISPLAY\" > '" + displayFile.toUtf8() + "'\nexec echo \"$WAYLAND_DISPLAY\" > '"
                           + waylandFile.toUtf8() + "'\n"))
            return false;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("WLR_BACKENDS"), QStringLiteral("headless"));
        environment.insert(QStringLiteral("WLR_RENDERER"), QStringLiteral("pixman"));
        environment.insert(QStringLiteral("WLR_LIBINPUT_NO_DEVICES"), QStringLiteral("1"));
        environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
        environment.remove(QStringLiteral("DISPLAY"));
        environment.remove(QStringLiteral("SWAYSOCK"));
        m_sway.setProcessEnvironment(environment);
        m_sway.setStandardOutputFile(m_root.filePath(QStringLiteral("sway.log")));
        m_sway.setStandardErrorFile(m_root.filePath(QStringLiteral("sway.err")));
        m_sway.start(QStringLiteral("sway"), {QStringLiteral("-c"), m_root.filePath(QStringLiteral("sway.conf"))});
        if (!m_sway.waitForStarted(3000))
            return false;
        if (!waitUntil([&] { return readFile(displayFile).endsWith('\n') && readFile(waylandFile).endsWith('\n'); },
                       15000)) {
            qWarning("%s", readFile(m_root.filePath(QStringLiteral("sway.err"))).constData());
            return false;
        }
        m_xwaylandDisplay = QString::fromUtf8(readFile(displayFile).trimmed());
        m_waylandName = QString::fromUtf8(readFile(waylandFile).trimmed());
        const QDir runtime(QString::fromUtf8(qgetenv("XDG_RUNTIME_DIR")));
        const QStringList sockets = runtime.entryList({QStringLiteral("sway-ipc.*.sock")}, QDir::System | QDir::Files);
        if (sockets.isEmpty() || m_waylandName.isEmpty() || m_xwaylandDisplay.isEmpty())
            return false;
        m_swaySocket = runtime.filePath(sockets.first());
        qputenv("SWAYSOCK", m_swaySocket.toUtf8());
        qputenv("WAYLAND_DISPLAY", m_waylandName.toUtf8());
        return true;
    }

    bool startX11() {
        if (m_xvfb.state() != QProcess::NotRunning)
            return !m_x11Display.isEmpty();
        m_x11Display = QStringLiteral(":%1").arg(80 + (QCoreApplication::applicationPid() % 40));
        m_xvfb.setStandardErrorFile(m_root.filePath(QStringLiteral("xvfb.err")));
        m_xvfb.start(QStringLiteral("Xvfb"),
                     {m_x11Display, QStringLiteral("-screen"), QStringLiteral("0"), QStringLiteral("1280x720x24"),
                      QStringLiteral("-nolisten"), QStringLiteral("tcp")});
        if (!m_xvfb.waitForStarted(3000))
            return false;
        const QString socket = QStringLiteral("/tmp/.X11-unix/X%1").arg(m_x11Display.mid(1));
        if (!waitUntil([&] { return QFile::exists(socket); }, 5000))
            return false;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("DISPLAY"), m_x11Display);
        environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
        m_openbox.setProcessEnvironment(environment);
        m_openbox.setStandardErrorFile(m_root.filePath(QStringLiteral("openbox.err")));
        m_openbox.start(QStringLiteral("openbox"), {QStringLiteral("--sm-disable")});
        if (!m_openbox.waitForStarted(3000))
            return false;
        return waitUntil([&] {
            QProcess probe;
            probe.setProcessEnvironment(environment);
            probe.start(QStringLiteral("xprop"), {QStringLiteral("-root"), QStringLiteral("_NET_SUPPORTING_WM_CHECK")});
            return probe.waitForFinished(500) && probe.readAllStandardOutput().contains("window id");
        }, 5000);
    }

    QProcessEnvironment displayEnvironment(const QString &display, bool wayland) const {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
        environment.remove(QStringLiteral("DISPLAY"));
        if (wayland)
            environment.insert(QStringLiteral("WAYLAND_DISPLAY"), display);
        else
            environment.insert(QStringLiteral("DISPLAY"), display);
        return environment;
    }

    std::unique_ptr<QProcess> launch(const QString &program, const QStringList &arguments,
                                     const QProcessEnvironment &environment) {
        auto process = std::make_unique<QProcess>();
        process->setProcessEnvironment(environment);
        process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process->start(program, arguments);
        return process;
    }

private slots:
    void initTestCase() {
        isolate();
        SKIP_IF_MISSING("dbus-daemon");
        startBus();
    }

    void cleanupTestCase() {
        stopProcess(&m_openbox);
        stopProcess(&m_xvfb);
        stopProcess(&m_sway);
        stopProcess(&m_bus);
    }

    void activeWindowParsingAndTerminals() {
        const auto parsed = parseHyprlandWindow(QJsonObject{
            {QStringLiteral("class"), QStringLiteral("Alacritty")},
            {QStringLiteral("title"), QStringLiteral("zsh")},
            {QStringLiteral("address"), QStringLiteral("  0xabc  ")},
            {QStringLiteral("pid"), 1234},
        });
        QVERIFY(parsed);
        QCOMPARE(parsed->appId, QStringLiteral("Alacritty"));
        QCOMPARE(parsed->title, QStringLiteral("zsh"));
        QCOMPARE(parsed->id, QStringLiteral("0xabc"));
        QCOMPARE(parsed->pid, qint64(1234));
        QVERIFY(!parseHyprlandWindow(QJsonObject()));
        QJsonObject pidOnly;
        pidOnly.insert(QStringLiteral("pid"), 9);
        QVERIFY(!parseHyprlandWindow(pidOnly));

        QVERIFY(isTerminalApp(QStringLiteral("Alacritty")));
        QVERIFY(isTerminalApp(QStringLiteral("org.wezfurlong.wezterm")));
        QVERIFY(isTerminalApp(QStringLiteral("org.gnome.Console")));
        QVERIFY(isTerminalApp(QStringLiteral("org.gnome.Ptyxis")));
        QVERIFY(isTerminalApp(QStringLiteral("xfce4-terminal")));
        QVERIFY(isTerminalApp(QStringLiteral("qterminal")));
        QVERIFY(isTerminalApp(QStringLiteral("kgx")));
        QVERIFY(!isTerminalApp(QStringLiteral("brave-origin")));
        QVERIFY(!isTerminalApp(QStringLiteral("steam")));
    }

    void swayTreeParsing() {
        const auto wayland = focusedInSwayTree(QJsonDocument::fromJson(
            "{\"nodes\":[{\"nodes\":[{\"focused\":true,\"pid\":44,\"id\":7,\"app_id\":\"foot\",\"name\":\"Foot Target\"}]}]}")
                                                    .object());
        QVERIFY(wayland);
        QCOMPARE(wayland->appId, QStringLiteral("foot"));
        QCOMPARE(wayland->title, QStringLiteral("Foot Target"));
        QCOMPARE(wayland->id, QStringLiteral("7"));
        QCOMPARE(wayland->pid, qint64(44));

        const auto xwayland = focusedInSwayTree(QJsonDocument::fromJson(
            "{\"floating_nodes\":[{\"focused\":true,\"pid\":465,\"id\":11,\"app_id\":null,\"name\":\"X11 Target\","
            "\"window_properties\":{\"instance\":\"kivi-test-target\",\"class\":\"Target.py\"}}]}")
                                                     .object());
        QVERIFY(xwayland);
        QCOMPARE(xwayland->appId, QStringLiteral("Target.py"));
        QCOMPARE(xwayland->title, QStringLiteral("X11 Target"));
        QCOMPARE(xwayland->id, QStringLiteral("11"));
        QCOMPARE(xwayland->pid, qint64(465));
        QJsonObject focusedWithoutPid;
        focusedWithoutPid.insert(QStringLiteral("focused"), true);
        QVERIFY(!focusedInSwayTree(focusedWithoutPid));
    }

    void terminalPasswordLockRemoteAndKiviRules() {
        for (const QString &terminal : kOldTerminals) {
            QVERIFY2(isTerminalApp(terminal), qPrintable(terminal));
            QVERIFY2(isTerminalApp(terminal.toUpper()), qPrintable(terminal));
        }
        for (const QString &app : kOldSensitiveApps) {
            QVERIFY2(isSensitiveWindow(window(app)), qPrintable(app));
            QVERIFY2(isSensitiveWindow(window(app.toUpper())), qPrintable(app));
        }
        for (const QString &title : kOldSensitiveTitles) {
            QVERIFY2(isSensitiveWindow(window({}, QStringLiteral("Prefix ") + title + QStringLiteral(" suffix"))),
                     qPrintable(title));
            QVERIFY2(isSensitiveWindow(window({}, title.toUpper())), qPrintable(title));
        }
        QVERIFY(!isSensitiveWindow(window(QStringLiteral("firefox"), QStringLiteral("Inbox"))));
        QVERIFY(!isSensitiveWindow(window({}, QStringLiteral("Weekly notes"))));
        QVERIFY(isSensitiveWindow(window(QStringLiteral("org.keepassxc.KeePassXC"))));
        QVERIFY(isSensitiveWindow(window({}, QStringLiteral("Enter your password"))));

        QVERIFY(isKiviApp(QStringLiteral("kivi")));
        QVERIFY(isKiviApp(QStringLiteral("Kivi")));
        QVERIFY(isKiviApp(QStringLiteral("KIVI")));
        QVERIFY(isKiviApp(QString::fromLatin1(kAppId)));
        QVERIFY(!isKiviApp(QStringLiteral("kivi-test")));
        QVERIFY(!isKiviApp(QStringLiteral("steam")));
        QVERIFY(!isKiviApp({}));
    }

    void realDesktopIdsAndClasses() {
        const QStringList terminals{
            QStringLiteral("kitty"),
            QStringLiteral("Alacritty"),
            QStringLiteral("foot"),
            QStringLiteral("org.codeberg.dnkl.foot"),
            QStringLiteral("org.wezfurlong.wezterm"),
            QStringLiteral("com.mitchellh.ghostty"),
            QStringLiteral("XTerm"),
            QStringLiteral("xterm"),
            QStringLiteral("konsole"),
            QStringLiteral("org.kde.konsole"),
            QStringLiteral("Gnome-terminal"),
            QStringLiteral("gnome-terminal-server"),
            QStringLiteral("org.gnome.Terminal"),
            QStringLiteral("org.gnome.Console"),
            QStringLiteral("kgx"),
            QStringLiteral("com.gexperts.Tilix"),
            QStringLiteral("tilix"),
            QStringLiteral("org.kde.yakuake"),
            QStringLiteral("yakuake"),
            QStringLiteral("xfce4-terminal"),
            QStringLiteral("qterminal"),
            QStringLiteral("terminator"),
            QStringLiteral("io.elementary.terminal"),
            QStringLiteral("com.raggesilver.BlackBox"),
        };
        for (const QString &appId : terminals)
            QVERIFY2(isTerminalApp(appId), qPrintable(appId));

        const QStringList sensitive{
            QStringLiteral("keepassxc"),
            QStringLiteral("org.keepassxc.KeePassXC"),
            QStringLiteral("bitwarden"),
            QStringLiteral("Bitwarden"),
            QStringLiteral("com.bitwarden.desktop"),
            QStringLiteral("1Password"),
            QStringLiteral("com.1password.1password"),
            QStringLiteral("org.remmina.Remmina"),
            QStringLiteral("remmina"),
            QStringLiteral("xfreerdp"),
            QStringLiteral("virt-manager"),
            QStringLiteral("looking-glass-client"),
            QStringLiteral("gnucash"),
            QStringLiteral("org.gnucash.GnuCash"),
            QStringLiteral("homebank"),
            QStringLiteral("org.gnome.seahorse.Application"),
            QStringLiteral("org.kde.kwalletmanager5"),
            QStringLiteral("kwalletmanager5"),
            QStringLiteral("pinentry-gtk-2"),
            QStringLiteral("polkit-gnome-authentication-agent-1"),
            QStringLiteral("polkit-kde-authentication-agent-1"),
            QStringLiteral("i3lock-color"),
            QStringLiteral("xscreensaver-auth"),
            QStringLiteral("xfce4-screensaver-dialog"),
            QStringLiteral("kivi"),
        };
        for (const QString &appId : sensitive) {
            if (appId == QLatin1String("kivi"))
                QVERIFY2(isKiviApp(appId), qPrintable(appId));
            else
                QVERIFY2(isSensitiveWindow(window(appId)), qPrintable(appId));
        }
        QVERIFY(!isTerminalApp(QStringLiteral("steam")));
        QVERIFY(!isTerminalApp(QStringLiteral("org.gnome.TextEditor")));
    }

    void realClassesTheNeedlesMiss() {
        // virt-viewer's desktop file and binary are remote-viewer.
        // Proton Pass is me.proton.Pass / proton-pass, not protonpass.
        // GNOME's keyring prompt is gcr-prompter, not gnome-keyring.
        const QStringList missed{QStringLiteral("remote-viewer"), QStringLiteral("proton-pass"),
                                 QStringLiteral("me.proton.Pass"), QStringLiteral("gcr-prompter")};
        for (const QString &appId : missed)
            QVERIFY2(isSensitiveWindow(window(appId)), qPrintable(appId));
    }

    void sameWindowRules() {
        const FocusedWindow full = window(QStringLiteral("Alacritty"), QStringLiteral("zsh"), QStringLiteral("0xAbC"), 9);
        QVERIFY(isSameApp(full, window(QStringLiteral("alacritty"), QStringLiteral("other"), QStringLiteral("0x1"), 9)));
        QVERIFY(!isSameApp(full, window(QStringLiteral("foot"), QStringLiteral("zsh"), QStringLiteral("0xAbC"), 9)));
        QVERIFY(isSameApp(window(QStringLiteral("foot"), {}, {}, 4), window({}, QStringLiteral("title"), {}, 4)));
        QVERIFY(!isSameApp(full, window(QStringLiteral("Alacritty"), QStringLiteral("zsh"), QStringLiteral("0xAbC"), 8)));
        QVERIFY(isSameApp(window(QStringLiteral("Foot"), QStringLiteral("a")), window(QStringLiteral("foot"), {})));
        QVERIFY(!isSameApp(window(QStringLiteral("foot"), QStringLiteral("a")), window(QStringLiteral("foot"), QStringLiteral("b"))));
        QVERIFY(isSameApp(window({}, QStringLiteral("same")), window({}, QStringLiteral("same"))));
        QVERIFY(!isSameApp(window({}, QStringLiteral("same")), window({}, QStringLiteral("other"))));
        QVERIFY(!isSameApp(window({}, {}), window({}, {})));

        QVERIFY(isSameWindow(full, window(QStringLiteral("alacritty"), QStringLiteral("changed"), QStringLiteral("0xabc"), 9)));
        QVERIFY(!isSameWindow(full, window(QStringLiteral("Alacritty"), QStringLiteral("zsh"), QStringLiteral("0xdef"), 9)));
        QVERIFY(!isSameWindow(window(QStringLiteral("foot"), QStringLiteral("t"), {}, 3),
                              window(QStringLiteral("foot"), QStringLiteral("t"), {}, 3)));
        QVERIFY(isSameView(full, window(QStringLiteral("Alacritty"), QStringLiteral("zsh"), QStringLiteral("0xabc"), 9)));
        QVERIFY(!isSameView(full, window(QStringLiteral("Alacritty"), QStringLiteral("bash"), QStringLiteral("0xabc"), 9)));
        QVERIFY(isVerifiable(full));
        QVERIFY(!isVerifiable(window(QStringLiteral("foot"), QStringLiteral("t"), QStringLiteral("1"), 0)));
        QVERIFY(!isVerifiable(window(QStringLiteral("foot"), {}, QStringLiteral("1"), 2)));
    }

    void unnamedWindowsAreNotTheSameApp() {
        QVERIFY(!isSameApp(window({}, {}, {}, 7), window({}, {}, {}, 7)));
    }

    void swayIpcFraming() {
        const QByteArray payload = QByteArrayLiteral("{\"ok\":true}");
        QByteArray buffer = sway::frame(sway::kGetTree, payload);
        buffer += sway::frame(sway::kGetOutputs, QByteArrayLiteral("[1]"));
        const auto first = sway::take(buffer);
        QVERIFY(first);
        QCOMPARE(first->first, sway::kGetTree);
        QCOMPARE(first->second, payload);
        const auto second = sway::take(buffer);
        QVERIFY(second);
        QCOMPARE(second->first, sway::kGetOutputs);
        QVERIFY(buffer.isEmpty());

        QByteArray partial = sway::frame(sway::kGetTree, payload);
        partial.chop(3);
        const qsizetype size = partial.size();
        QVERIFY(!sway::take(partial));
        QCOMPARE(partial.size(), size);
        QByteArray junk("nope-not-i3");
        QVERIFY(!sway::take(junk));
    }

    void swayIpcQuery() {
        // query waits on its own socket, so the peer has to accept on another thread,
        // the way a real sway process would.
        const QString path = m_root.filePath(QStringLiteral("fake-sway.sock"));
        struct PeerThread : QThread {
            QString path;
            QByteArray reply;
            std::atomic<bool> up{false};
            std::atomic<int> requests{0};
            void run() override {
                I3Peer peer(path);
                peer.reply = reply;
                up = peer.listening();
                exec();
                requests = peer.requests;
            }
        } peer;
        peer.path = path;
        peer.reply = QByteArrayLiteral("{\"focused\":false}");
        peer.start();
        QTRY_VERIFY(peer.up);
        const auto document = sway::query(path, sway::kGetTree, 1000);
        peer.quit();
        peer.wait();
        QVERIFY(document);
        QCOMPARE(document->object().value(QStringLiteral("focused")).toBool(), false);
        QCOMPARE(peer.requests.load(), 1);
        QVERIFY(!sway::query(m_root.filePath(QStringLiteral("missing.sock")), sway::kGetTree, 200));
    }

    void hyprlandTrackerReadsHyprctl() {
        const QString bin = m_root.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString calls = m_root.filePath(QStringLiteral("hyprctl-calls"));
        const QString response = m_root.filePath(QStringLiteral("hyprctl.json"));
        const QString script = bin + QStringLiteral("/hyprctl");
        QVERIFY(writeFile(script, "#!/bin/sh\nprintf '%s\\n' \"$*\" >> '" + calls.toUtf8() + "'\ncat '"
                                      + response.toUtf8() + "'\nexit \"${HYPR_EXIT:-0}\"\n"));
        QVERIFY(QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QByteArray savedPath = qgetenv("PATH");
        qputenv("PATH", bin.toUtf8() + ':' + savedPath);

        QVERIFY(writeFile(response, QByteArrayLiteral(
                                        "{\"class\":\"kitty\",\"title\":\"~\",\"address\":\"0x10\",\"pid\":42}\n")));
        auto tracker = makeHyprlandTracker();
        QCOMPARE(tracker->identity(), Identity::Full);
        const auto focused = tracker->current();
        QVERIFY(focused);
        QCOMPARE(focused->appId, QStringLiteral("kitty"));
        QCOMPARE(focused->title, QStringLiteral("~"));
        QCOMPARE(focused->id, QStringLiteral("0x10"));
        QCOMPARE(focused->pid, qint64(42));
        QCOMPARE(QString::fromUtf8(readFile(calls)).trimmed(), QStringLiteral("-j activewindow"));

        QVERIFY(writeFile(response, QByteArrayLiteral("{}\n")));
        QVERIFY(!tracker->current());
        QVERIFY(writeFile(response, QByteArrayLiteral("not json\n")));
        QVERIFY(!tracker->current());
        qputenv("HYPR_EXIT", "1");
        QVERIFY(writeFile(response, QByteArrayLiteral("{\"class\":\"x\"}\n")));
        QVERIFY(!tracker->current());
        qunsetenv("HYPR_EXIT");

        qputenv("PATH", QByteArrayLiteral("/usr/bin:/bin"));
        QVERIFY(!makeHyprlandTracker()->current());
        qputenv("PATH", savedPath);
    }

    void kwinTrackerAbsentWithoutService() {
        QVERIFY(!makeKWinTracker());
    }

    void kwinTrackerLoadsTheScript() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        KWinScripting scripting;
        KWinScript script;
        script.onRun = [&] {
            QDBusMessage call = QDBusMessage::createMethodCall(
                bus.baseService(), QStringLiteral("/io/github/prathamdby/kivi/Window"),
                QStringLiteral("io.github.prathamdby.kivi.WindowReport"), QStringLiteral("Update"));
            call << QStringLiteral("{uuid}") << QStringLiteral("org.kde.konsole") << QStringLiteral("Konsole") << 15;
            bus.call(call, QDBus::NoBlock);
        };
        QVERIFY(bus.registerService(QStringLiteral("org.kde.KWin")));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting"), &scripting, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting/Script7"), &script, QDBusConnection::ExportAllSlots));

        auto tracker = makeKWinTracker();
        QVERIFY2(tracker, qPrintable(QString::fromUtf8(readFile(scripting.scriptPath))));
        QCOMPARE(tracker->identity(), Identity::Full);
        QTRY_VERIFY(tracker->current());
        QCOMPARE(tracker->current()->id, QStringLiteral("{uuid}"));
        QCOMPARE(tracker->current()->appId, QStringLiteral("org.kde.konsole"));
        QCOMPARE(tracker->current()->title, QStringLiteral("Konsole"));
        QCOMPARE(tracker->current()->pid, qint64(15));
        QCOMPARE(scripting.loads, 1);
        QCOMPARE(script.runs, 1);
        QCOMPARE(scripting.plugin, QStringLiteral("kivi-window-%1").arg(QCoreApplication::applicationPid()));
        const QString source = QString::fromUtf8(readFile(scripting.scriptPath));
        QVERIFY(source.contains(QStringLiteral("workspace.windowActivated.connect")));
        QVERIFY(source.contains(QStringLiteral("captionChanged.connect")));
        QVERIFY(source.contains(QStringLiteral("workspace.activeWindow")));
        QVERIFY(source.contains(QStringLiteral("internalId")));
        QVERIFY(source.contains(QStringLiteral("resourceClass")));
        QVERIFY(source.contains(QStringLiteral("caption")));
        QVERIFY(source.contains(QStringLiteral("/io/github/prathamdby/kivi/Window")));
        QVERIFY(source.contains(QStringLiteral("io.github.prathamdby.kivi.WindowReport")));
        QVERIFY(source.contains(bus.baseService()));

        ScriptWindow first;
        first.internalId = QStringLiteral("id-1");
        first.resourceClass = QStringLiteral("org.kde.konsole");
        first.caption = QStringLiteral("one");
        first.pid = 15;
        ScriptWindow second;
        second.internalId = QStringLiteral("id-2");
        second.resourceClass = QStringLiteral("foot");
        second.caption = QStringLiteral("two");
        second.pid = 16;
        ScriptWorkspace workspace;
        workspace.active = &first;
        ScriptCalls calls;
        QJSEngine engine;
        QJSEngine::setObjectOwnership(&calls, QJSEngine::CppOwnership);
        QJSEngine::setObjectOwnership(&workspace, QJSEngine::CppOwnership);
        QJSEngine::setObjectOwnership(&first, QJSEngine::CppOwnership);
        QJSEngine::setObjectOwnership(&second, QJSEngine::CppOwnership);
        engine.globalObject().setProperty(QStringLiteral("recorder"), engine.newQObject(&calls));
        engine.globalObject().setProperty(QStringLiteral("workspace"), engine.newQObject(&workspace));
        const QString callDBusStub = QStringLiteral("function callDBus(s,p,i,m,id,app,title,pid)") + QChar('{')
                                      + QStringLiteral("recorder.record(s,p,i,m,id,app,title,pid);") + QChar('}');
        QVERIFY(!engine.evaluate(callDBusStub).isError());
        const QJSValue evaluated = engine.evaluate(source);
        QVERIFY2(!evaluated.isError(), qPrintable(evaluated.toString()));
        QCOMPARE(calls.calls.size(), 1);
        QCOMPARE(calls.calls.at(0).id, QStringLiteral("id-1"));
        QCOMPARE(calls.calls.at(0).appId, QStringLiteral("org.kde.konsole"));
        QCOMPARE(calls.calls.at(0).title, QStringLiteral("one"));
        QCOMPARE(calls.calls.at(0).pid, 15);
        QCOMPARE(calls.calls.at(0).path, QStringLiteral("/io/github/prathamdby/kivi/Window"));
        QCOMPARE(calls.calls.at(0).interface, QStringLiteral("io.github.prathamdby.kivi.WindowReport"));
        QCOMPARE(calls.calls.at(0).method, QStringLiteral("Update"));

        first.caption = QStringLiteral("renamed");
        emit first.captionChanged();
        QCOMPARE(calls.calls.size(), 2);
        QCOMPARE(calls.calls.at(1).title, QStringLiteral("renamed"));
        workspace.activate(&second);
        QCOMPARE(calls.calls.size(), 3);
        QCOMPARE(calls.calls.at(2).id, QStringLiteral("id-2"));
        QCOMPARE(calls.calls.at(2).appId, QStringLiteral("foot"));

        QDBusMessage empty = QDBusMessage::createMethodCall(
            bus.baseService(), QStringLiteral("/io/github/prathamdby/kivi/Window"),
            QStringLiteral("io.github.prathamdby.kivi.WindowReport"), QStringLiteral("Update"));
        empty << QString() << QString() << QString() << 0;
        QVERIFY(bus.call(empty).type() == QDBusMessage::ReplyMessage);
        QVERIFY(!tracker->current());

        tracker.reset();
        // load() drops any previous script, and the destructor drops the one it loaded.
        QCOMPARE(scripting.unloads, 2);
        bus.unregisterObject(QStringLiteral("/Scripting"));
        bus.unregisterObject(QStringLiteral("/Scripting/Script7"));
        bus.unregisterService(QStringLiteral("org.kde.KWin"));
    }

    void kwinIgnoresACallerThatIsNotKWin() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        KWinScripting scripting;
        KWinScript script;
        script.onRun = [&] {
            QDBusMessage call = QDBusMessage::createMethodCall(
                bus.baseService(), QStringLiteral("/io/github/prathamdby/kivi/Window"),
                QStringLiteral("io.github.prathamdby.kivi.WindowReport"), QStringLiteral("Update"));
            call << QStringLiteral("{uuid}") << QStringLiteral("org.kde.konsole") << QStringLiteral("Konsole") << 15;
            bus.call(call, QDBus::NoBlock);
        };
        QVERIFY(bus.registerService(QStringLiteral("org.kde.KWin")));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting"), &scripting, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting/Script7"), &script, QDBusConnection::ExportAllSlots));

        auto tracker = makeKWinTracker();
        QVERIFY(tracker);
        QTRY_VERIFY(tracker->current());

        const QString name = QStringLiteral("kivi-stranger");
        QDBusConnection::disconnectFromBus(name);
        QDBusConnection stranger = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        QVERIFY(stranger.isConnected());
        QDBusMessage stolen = QDBusMessage::createMethodCall(
            bus.baseService(), QStringLiteral("/io/github/prathamdby/kivi/Window"),
            QStringLiteral("io.github.prathamdby.kivi.WindowReport"), QStringLiteral("Update"));
        stolen << QStringLiteral("stolen") << QStringLiteral("evil") << QStringLiteral("nope") << 99;
        const QDBusMessage reply = stranger.call(stolen, QDBus::BlockWithGui);
        QVERIFY2(reply.type() == QDBusMessage::ReplyMessage,
                 qPrintable(reply.errorName() + QLatin1Char(' ') + reply.errorMessage()));
        QCOMPARE(tracker->current()->id, QStringLiteral("{uuid}"));
        QCOMPARE(tracker->current()->appId, QStringLiteral("org.kde.konsole"));
        QCOMPARE(tracker->current()->pid, qint64(15));

        tracker.reset();
        QDBusConnection::disconnectFromBus(name);
        bus.unregisterObject(QStringLiteral("/Scripting"));
        bus.unregisterObject(QStringLiteral("/Scripting/Script7"));
        bus.unregisterService(QStringLiteral("org.kde.KWin"));
    }

    void gnomeTrackerAbsentWithoutExtension() {
        QVERIFY(!makeGnomeTracker());
    }

    void gnomeTrackerReadsTheShell() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        GnomeShell shell;
        QVERIFY(bus.registerService(QStringLiteral("org.gnome.Shell")));
        QVERIFY(bus.registerVirtualObject(QStringLiteral("/io/github/prathamdby/kivi/Shell"), &shell));

        auto tracker = makeGnomeTracker();
        QVERIFY(tracker);
        QCOMPARE(tracker->identity(), Identity::Full);
        QVERIFY(shell.calls >= 1);
        QCOMPARE(shell.path, QStringLiteral("/io/github/prathamdby/kivi/Shell"));
        QCOMPARE(shell.interface, QStringLiteral("io.github.prathamdby.kivi.Shell"));
        QCOMPARE(shell.member, QStringLiteral("GetFocusedWindow"));
        const auto focused = tracker->current();
        QVERIFY(focused);
        QCOMPARE(focused->id, QStringLiteral("41"));
        QCOMPARE(focused->appId, QStringLiteral("org.kde.konsole"));
        QCOMPARE(focused->title, QStringLiteral("shell"));
        QCOMPARE(focused->pid, qint64(77));

        shell.id.clear();
        QVERIFY(!tracker->current());
        shell.id = QStringLiteral("42");
        shell.appId = QStringLiteral("foot");
        shell.title = QStringLiteral("Foot Target");
        shell.pid = 9;
        const auto next = tracker->current();
        QVERIFY(next);
        QCOMPARE(next->appId, QStringLiteral("foot"));
        QCOMPARE(next->title, QStringLiteral("Foot Target"));
        QCOMPARE(next->pid, qint64(9));
        bus.unregisterObject(QStringLiteral("/io/github/prathamdby/kivi/Shell"));
        bus.unregisterService(QStringLiteral("org.gnome.Shell"));
    }

    void waylandConnectionNeedsACompositor() {
        const QByteArray savedDisplay = qgetenv("WAYLAND_DISPLAY");
        const QByteArray savedRuntime = qgetenv("XDG_RUNTIME_DIR");
        qunsetenv("WAYLAND_DISPLAY");
        QTemporaryDir empty;
        QVERIFY(empty.isValid());
        QVERIFY(QFile::setPermissions(empty.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        qputenv("XDG_RUNTIME_DIR", empty.path().toUtf8());
        QVERIFY(!WaylandConnection::open());
        if (savedDisplay.isEmpty())
            qunsetenv("WAYLAND_DISPLAY");
        else
            qputenv("WAYLAND_DISPLAY", savedDisplay);
        qputenv("XDG_RUNTIME_DIR", savedRuntime);
    }

    void x11ConnectionNeedsAServer() {
        const QByteArray saved = qgetenv("DISPLAY");
        qputenv("DISPLAY", QByteArrayLiteral(":61"));
        QVERIFY(!X11Connection::open());
        if (saved.isEmpty())
            qunsetenv("DISPLAY");
        else
            qputenv("DISPLAY", saved);
    }

    void swayTrackerOnHeadlessSway() {
        SKIP_IF_MISSING("sway", "swaymsg", "foot", "Xwayland", "xterm");
        QVERIFY2(startSway(), readFile(m_root.filePath(QStringLiteral("sway.err"))).constData());
        auto tracker = makeSwayTracker(m_swaySocket);
        QCOMPARE(tracker->identity(), Identity::Full);

        auto first = launch(QStringLiteral("foot"), {QStringLiteral("--title"), QStringLiteral("kivi-wayland-a"), QStringLiteral("sleep"), QStringLiteral("60")},
                            displayEnvironment(m_waylandName, true));
        QVERIFY(first->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title == QLatin1String("kivi-wayland-a"),
                                 10000);
        QCOMPARE(tracker->current()->appId, QStringLiteral("foot"));
        QCOMPARE(tracker->current()->pid, qint64(first->processId()));
        QVERIFY(!tracker->current()->id.isEmpty());
        QVERIFY(isTerminalApp(tracker->current()->appId));

        auto second = launch(QStringLiteral("foot"), {QStringLiteral("--title"), QStringLiteral("kivi-wayland-b"), QStringLiteral("sleep"), QStringLiteral("60")},
                             displayEnvironment(m_waylandName, true));
        QVERIFY(second->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title == QLatin1String("kivi-wayland-b"),
                                 10000);
        QCOMPARE(tracker->current()->pid, qint64(second->processId()));

        QProcess focus;
        focus.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        focus.start(QStringLiteral("swaymsg"),
                    {QStringLiteral("-s"), m_swaySocket, QStringLiteral("[title=\"kivi-wayland-a\"]"),
                     QStringLiteral("focus")});
        QVERIFY(focus.waitForFinished(3000));
        QCOMPARE(focus.exitCode(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(tracker->current()->title, QStringLiteral("kivi-wayland-a"), 5000);

        auto xterm = launch(QStringLiteral("xterm"),
                            {QStringLiteral("-fa"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("-T"),
                             QStringLiteral("kivi-xwayland"), QStringLiteral("-e"), QStringLiteral("sleep"),
                             QStringLiteral("60")},
                            displayEnvironment(m_xwaylandDisplay, false));
        QVERIFY(xterm->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title.contains(QLatin1String("kivi-xwayland")),
                                 10000);
        const auto xfocused = tracker->current();
        QVERIFY(xfocused);
        QCOMPARE(xfocused->pid, qint64(xterm->processId()));
        QVERIFY2(xfocused->appId.contains(QLatin1String("term"), Qt::CaseInsensitive)
                     || xfocused->appId.contains(QLatin1String("XTerm")),
                 qPrintable(xfocused->appId));
        QVERIFY(isTerminalApp(xfocused->appId));

        const auto tree = sway::query(m_swaySocket, sway::kGetTree, 2000);
        QVERIFY(tree);
        const auto fromTree = focusedInSwayTree(tree->object());
        QVERIFY(fromTree);
        QCOMPARE(tracker->current()->appId, fromTree->appId);
        QCOMPARE(tracker->current()->title, fromTree->title);
        QCOMPARE(tracker->current()->id, fromTree->id);
        QCOMPARE(tracker->current()->pid, fromTree->pid);

        stopProcess(xterm.get());
        stopProcess(second.get());
        stopProcess(first.get());
    }

    void waylandConnectionReadsTheSeatKeymap() {
        SKIP_IF_MISSING("sway", "swaymsg", "wtype");
        QVERIFY2(startSway(), readFile(m_root.filePath(QStringLiteral("sway.err"))).constData());
        auto connection = WaylandConnection::open();
        QVERIFY(connection);
        // The seat has no keyboard, and so no keymap, until a virtual one appears.
        // Asking too early must not cost the connection.
        QVERIFY(connection->keymap().isEmpty());
        auto keyboard = launch(QStringLiteral("wtype"),
                               {QStringLiteral("-M"), QStringLiteral("shift"), QStringLiteral("-m"),
                                QStringLiteral("shift"), QStringLiteral("-s"), QStringLiteral("10000")},
                               displayEnvironment(m_waylandName, true));
        QVERIFY(keyboard->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(connection->keymap().startsWith("xkb_keymap"), 5000);
        stopProcess(keyboard.get());
    }

    void toplevelTrackerOnSway() {
        SKIP_IF_MISSING("sway", "swaymsg", "foot");
        QVERIFY2(startSway(), readFile(m_root.filePath(QStringLiteral("sway.err"))).constData());
        auto connection = WaylandConnection::open();
        QVERIFY(connection);
        QVERIFY(connection->has("zwlr_foreign_toplevel_manager_v1"));
        auto tracker = makeToplevelTracker(*connection);
        QVERIFY(tracker);
        QCOMPARE(tracker->identity(), Identity::NoPid);

        auto foot = launch(QStringLiteral("foot"), {QStringLiteral("--title"), QStringLiteral("kivi-toplevel"), QStringLiteral("sleep"), QStringLiteral("60")},
                           displayEnvironment(m_waylandName, true));
        QVERIFY(foot->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title == QLatin1String("kivi-toplevel"),
                                 10000);
        QCOMPARE(tracker->current()->appId, QStringLiteral("foot"));
        QCOMPARE(tracker->current()->pid, qint64(0));
        QVERIFY(!tracker->current()->id.isEmpty());

        QSignalSpy changed(tracker.get(), &WindowTracker::changed);
        auto other = launch(QStringLiteral("foot"), {QStringLiteral("--title"), QStringLiteral("kivi-toplevel-b"), QStringLiteral("sleep"), QStringLiteral("60")},
                            displayEnvironment(m_waylandName, true));
        QVERIFY(other->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title == QLatin1String("kivi-toplevel-b"),
                                 10000);
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() > 0, 3000);
        stopProcess(other.get());
        stopProcess(foot.get());
    }

    void x11ConnectionRoundTrip() {
        SKIP_IF_MISSING("Xvfb", "openbox");
        QVERIFY2(startX11(), readFile(m_root.filePath(QStringLiteral("xvfb.err"))).constData());
        qputenv("DISPLAY", m_x11Display.toUtf8());
        auto x = X11Connection::open();
        QVERIFY(x);
        QVERIFY(x->root() != XCB_WINDOW_NONE);
        QCOMPARE(x->atomName(x->atom("WM_CLASS")), QByteArray("WM_CLASS"));

        const xcb_window_t window = x->createWindow();
        const QByteArray payload("hello");
        xcb_change_property(x->get(), XCB_PROP_MODE_REPLACE, window, x->atom("KIVI_TEST"), XCB_ATOM_STRING, 8,
                            uint32_t(payload.size()), payload.constData());
        x->flush();
        QCOMPARE(x->property(window, x->atom("KIVI_TEST")), payload);

        int notifies = 0;
        x->listen([&](const xcb_generic_event_t *event) {
            if ((event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY)
                ++notifies;
        });
        x->select(window, XCB_EVENT_MASK_PROPERTY_CHANGE);
        x->flush();
        const QByteArray next("again");
        xcb_change_property(x->get(), XCB_PROP_MODE_REPLACE, window, x->atom("KIVI_TEST"), XCB_ATOM_STRING, 8,
                            uint32_t(next.size()), next.constData());
        x->flush();
        QTRY_VERIFY_WITH_TIMEOUT(notifies > 0, 3000);
        QCOMPARE(x->property(window, x->atom("KIVI_TEST")), next);
    }

    void listenerDiesWithItsContext() {
        SKIP_IF_MISSING("Xvfb");
        QString display;
        for (int number = 40; number < 80 && display.isEmpty(); ++number) {
            if (!QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number)))
                display = QStringLiteral(":%1").arg(number);
        }
        QVERIFY(!display.isEmpty());
        QProcess xvfb;
        xvfb.start(QStringLiteral("Xvfb"), {display, QStringLiteral("-screen"), QStringLiteral("0"),
                                            QStringLiteral("64x64x24"), QStringLiteral("-nolisten"),
                                            QStringLiteral("tcp")});
        QVERIFY(xvfb.waitForStarted(3000));
        const QString socket = QStringLiteral("/tmp/.X11-unix/X%1").arg(display.mid(1));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(socket), 5000);
        const QByteArray saved = qgetenv("DISPLAY");
        qputenv("DISPLAY", display.toUtf8());

        auto x = X11Connection::open();
        QVERIFY(x);
        int calls = 0;
        auto *context = new QObject;
        x->listen(context, [&](const xcb_generic_event_t *) { ++calls; });
        delete context;

        const xcb_window_t window = x->createWindow();
        const QByteArray payload("gone");
        xcb_change_property(x->get(), XCB_PROP_MODE_REPLACE, window, x->atom("KIVI_TEST"), XCB_ATOM_STRING, 8,
                            uint32_t(payload.size()), payload.constData());
        x->flush();
        QTRY_VERIFY_WITH_TIMEOUT(x->property(window, x->atom("KIVI_TEST")) == payload, 3000);
        x->dispatch();
        QCOMPARE(calls, 0);

        x.reset();
        if (saved.isEmpty())
            qunsetenv("DISPLAY");
        else
            qputenv("DISPLAY", saved);
        xvfb.kill();
        xvfb.waitForFinished(1000);
    }

    void ewmhTrackerOnOpenbox() {
        SKIP_IF_MISSING("Xvfb", "openbox", "xterm", "wmctrl");
        QVERIFY2(startX11(), readFile(m_root.filePath(QStringLiteral("xvfb.err"))).constData());
        qputenv("DISPLAY", m_x11Display.toUtf8());
        auto x = X11Connection::open();
        QVERIFY(x);
        auto tracker = makeEwmhTracker(*x);
        QCOMPARE(tracker->identity(), Identity::Full);

        auto first = launch(QStringLiteral("xterm"),
                            {QStringLiteral("-fa"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("-T"),
                             QStringLiteral("kivi-x11-a"), QStringLiteral("-e"), QStringLiteral("sleep"),
                             QStringLiteral("60")},
                            displayEnvironment(m_x11Display, false));
        QVERIFY(first->waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title.contains(QLatin1String("kivi-x11-a")),
                                 10000);
        QCOMPARE(tracker->current()->appId, QStringLiteral("XTerm"));
        QCOMPARE(tracker->current()->pid, qint64(first->processId()));
        QVERIFY(tracker->current()->id.startsWith(QLatin1String("0x")));
        QVERIFY(isTerminalApp(tracker->current()->appId));

        QSignalSpy changed(tracker.get(), &WindowTracker::changed);
        auto second = launch(QStringLiteral("xterm"),
                             {QStringLiteral("-fa"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("-T"),
                              QStringLiteral("kivi-x11-b"), QStringLiteral("-e"), QStringLiteral("sleep"),
                              QStringLiteral("60")},
                             displayEnvironment(m_x11Display, false));
        QVERIFY(second->waitForStarted(3000));
        QProcess activate;
        activate.setProcessEnvironment(displayEnvironment(m_x11Display, false));
        activate.start(QStringLiteral("wmctrl"), {QStringLiteral("-a"), QStringLiteral("kivi-x11-b")});
        QVERIFY(activate.waitForFinished(3000));
        QTRY_VERIFY_WITH_TIMEOUT(tracker->current() && tracker->current()->title.contains(QLatin1String("kivi-x11-b")),
                                 8000);
        QCOMPARE(tracker->current()->pid, qint64(second->processId()));
        // The signal may still sit in xcb's queue, which empties when the loop blocks.
        QVERIFY2(changed.count() > 0 || changed.wait(3000), "EWMH tracker did not emit changed() on focus");

        stopProcess(second.get());
        stopProcess(first.get());
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    DesktopWindowTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_window_tests.moc"
