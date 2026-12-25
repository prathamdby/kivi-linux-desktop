#pragma once

#include "fake_portal.h"

#include "desktop/portal/remote_desktop.h"
#include "desktop/wayland/connection.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <sys/stat.h>

namespace support {

using namespace Qt::StringLiterals;

inline bool preparePrivateHome(QTemporaryDir &home) {
    if (!home.isValid())
        return false;
    const QString root = home.path();
    const QString runtime = root + u"/runtime"_s;
    if (!QDir().mkpath(runtime))
        return false;
    if (chmod(root.toUtf8().constData(), 0700) != 0 || chmod(runtime.toUtf8().constData(), 0700) != 0)
        return false;
    qunsetenv("DBUS_SESSION_BUS_ADDRESS");
    qunsetenv("DISPLAY");
    qunsetenv("WAYLAND_DISPLAY");
    qunsetenv("SWAYSOCK");
    qunsetenv("KIVI_DATA_DIR");
    qunsetenv("KIVI_CONFIG_DIR");
    qunsetenv("KIVI_RUNTIME_DIR");
    qunsetenv("XDG_CURRENT_DESKTOP");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("KIVI_DISABLE_SECRET_SERVICE", "1");
    qputenv("XDG_DATA_HOME", (root + u"/data"_s).toUtf8());
    qputenv("XDG_CONFIG_HOME", (root + u"/config"_s).toUtf8());
    qputenv("XDG_CACHE_HOME", (root + u"/cache"_s).toUtf8());
    qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
    return true;
}

inline void nameTheApplication() {
    QCoreApplication::setApplicationName(u"kivi"_s);
    QCoreApplication::setOrganizationName(QString());
}

inline bool waitUntil(const std::function<bool()> &ready, int timeoutMs) {
    if (ready())
        return true;
    QTimer timer;
    timer.setInterval(Kivi::kTimings.ipc.startPoll);
    QSignalSpy tick(&timer, &QTimer::timeout);
    timer.start();
    QElapsedTimer clock;
    clock.start();
    while (!ready()) {
        if (clock.elapsed() >= timeoutMs)
            return false;
        tick.wait(Kivi::kTimings.ipc.startPollProbe);
    }
    return true;
}

inline bool command(const QString &program, const QStringList &arguments, int timeoutMs, QByteArray *output,
                    QByteArray *errors) {
    QProcess process;
    QSignalSpy finished(&process, &QProcess::finished);
    process.start(program, arguments);
    if (!finished.wait(timeoutMs))
        return false;
    if (output)
        *output = process.readAllStandardOutput();
    if (errors)
        *errors = process.readAllStandardError();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

// A private sway seat and session bus. Nothing here talks to a real desktop.
class PortalRig {
public:
    FakePortal portal;
    std::unique_ptr<kivi::desktop::WaylandConnection> wayland;

    bool start(QString *error) {
        runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtime.isEmpty() || !QFileInfo(runtime).isDir()) {
            *error = u"private runtime dir was not prepared"_s;
            return false;
        }
        if (!QFile::exists(u"/usr/bin/sway"_s) && QStandardPaths::findExecutable(u"sway"_s).isEmpty()) {
            *error = u"sway is not installed"_s;
            return false;
        }
        if (!startSway(error) || !startKeyboard(error) || !startBus(error))
            return false;
        return portal.start(error);
    }

    void stop() {
        waitUntil([this] { return portal.readersDone(); }, Kivi::kTimings.desktop.ownClipboardWrite);
        if (QDBusConnection::sessionBus().isConnected())
            QDBusConnection::sessionBus().unregisterService(kPortalService);
        wayland.reset();
        stopProcess(keyboard);
        stopProcess(sway);
        stopProcess(bus);
    }

    bool swaymsg(const QString &commandText) const {
        QByteArray errors;
        const bool ok = command(u"swaymsg"_s, {u"-s"_s, swaySocket, commandText}, Kivi::kTimings.ipc.reply, nullptr,
                                &errors);
        if (!ok)
            qWarning("swaymsg failed: %s %s", qPrintable(commandText), errors.constData());
        return ok;
    }

    bool applyLayout(const QString &layout, const QString &variant) {
        // A blank virtual keyboard ignores a first layout until another one has
        // been stored. A variant change is what pushes the map.
        if (!pushLayout(layout, variant))
            return false;
        // A live client does not reliably see the replacement map.
        wayland.reset();
        wayland = kivi::desktop::WaylandConnection::open();
        if (!wayland)
            return false;
        const auto matches = [&] {
            const QByteArray keymap = wayland->keymap();
            if (layout == u"ru"_s && variant.isEmpty())
                return keymap.contains("Russian") && !keymap.contains("English (US)");
            if (variant == u"dvorak"_s)
                return keymap.contains("Dvorak");
            if (layout == u"ru,us"_s)
                return keymap.contains("Russian") && keymap.contains("English (US)");
            return keymap.contains("English (US)");
        };
        if (waitUntil(matches, Kivi::kTimings.ipc.reply))
            return true;
        const QByteArray keymap = wayland->keymap();
        const int symbols = keymap.indexOf("xkb_symbols");
        qWarning("layout %s variant %s keymap %d symbols %s", qPrintable(layout), qPrintable(variant),
                 int(keymap.size()), symbols < 0 ? "missing" : keymap.mid(symbols, 160).constData());
        QByteArray inputs;
        command(u"swaymsg"_s, {u"-s"_s, swaySocket, u"-t"_s, u"get_inputs"_s}, Kivi::kTimings.desktop.probeCommand,
                &inputs, nullptr);
        qWarning("%s", inputs.constData());
        return false;
    }

    kivi::desktop::PortalBackends openBackends(bool clipboard = true) {
        return kivi::desktop::makePortalBackends(*wayland, clipboard);
    }

private:
    bool writeSwayConfig(QString *config, QString *error) const {
        *config = runtime + u"/sway.conf"_s;
        QFile file(*config);
        if (!file.open(QIODevice::WriteOnly)) {
            *error = u"could not write the sway config"_s;
            return false;
        }
        const QByteArray text("xwayland disable\n");
        if (file.write(text) != text.size()) {
            *error = u"could not write the sway config"_s;
            return false;
        }
        return true;
    }

    bool startSway(QString *error) {
        QString config;
        if (!writeSwayConfig(&config, error))
            return false;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(u"WAYLAND_DISPLAY"_s);
        environment.remove(u"DISPLAY"_s);
        environment.remove(u"SWAYSOCK"_s);
        environment.remove(u"DBUS_SESSION_BUS_ADDRESS"_s);
        environment.insert(u"XDG_RUNTIME_DIR"_s, runtime);
        environment.insert(u"WLR_BACKENDS"_s, u"headless"_s);
        environment.insert(u"WLR_RENDERER"_s, u"pixman"_s);
        environment.insert(u"WLR_LIBINPUT_NO_DEVICES"_s, u"1"_s);
        swayLog = runtime + u"/sway.log"_s;
        sway.setProcessEnvironment(environment);
        sway.setStandardOutputFile(swayLog);
        sway.setStandardErrorFile(swayLog);
        busEnvironment = environment;
        QSignalSpy started(&sway, &QProcess::started);
        sway.start(u"sway"_s, {u"-c"_s, config});
        if (!started.wait(Kivi::kTimings.ipc.reply)) {
            *error = swayLogText(u"sway did not start"_s);
            return false;
        }
        if (!waitUntil([this] { return waylandSocket(); }, Kivi::kTimings.ipc.startWait)) {
            *error = swayLogText(u"no wayland socket"_s);
            return false;
        }
        if (waitUntil([this] { return swayIpcSocket(); }, Kivi::kTimings.ipc.reply))
            return true;
        *error = u"sway ipc socket did not appear"_s;
        return false;
    }

    bool startKeyboard(QString *error) {
        // get_keyboard before the seat has one makes the compositor close the connection.
        QSignalSpy started(&keyboard, &QProcess::started);
        keyboard.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        keyboard.start(u"wtype"_s, {u"-M"_s, u"shift"_s, u"-m"_s, u"shift"_s, u"-s"_s,
                                    QString::number(Kivi::kTimings.dictation.lateFinalWindow)});
        if (!started.wait(Kivi::kTimings.ipc.reply)) {
            *error = u"wtype did not start"_s;
            return false;
        }
        const bool seated = waitUntil(
            [this] {
                QByteArray inputs;
                return command(u"swaymsg"_s, {u"-s"_s, swaySocket, u"-t"_s, u"get_inputs"_s},
                               Kivi::kTimings.desktop.probeCommand, &inputs, nullptr)
                       && inputs.contains("wlr_virtual_keyboard");
            },
            Kivi::kTimings.ipc.startWait);
        if (!seated || !applyLayout(u"us"_s, QString())) {
            *error = seated ? u"US keymap was not applied"_s : u"virtual keyboard did not appear"_s;
            return false;
        }
        return true;
    }

    bool startBus(QString *error) {
        const QString address = u"unix:path="_s + runtime + u"/bus"_s;
        QSignalSpy started(&bus, &QProcess::started);
        bus.setProcessEnvironment(busEnvironment);
        bus.start(u"dbus-daemon"_s, {u"--session"_s, u"--nofork"_s, u"--nopidfile"_s, u"--address="_s + address});
        if (!started.wait(Kivi::kTimings.ipc.reply)) {
            *error = u"dbus-daemon did not start"_s;
            return false;
        }
        if (!waitUntil([this] { return QFile::exists(runtime + u"/bus"_s); }, Kivi::kTimings.ipc.reply)) {
            *error = u"session bus socket did not appear"_s;
            return false;
        }
        qputenv("DBUS_SESSION_BUS_ADDRESS", address.toUtf8());
        return true;
    }

    bool waylandSocket() {
        const QStringList sockets = QDir(runtime).entryList({u"wayland-*"_s}, QDir::System | QDir::Files);
        for (const QString &name : sockets) {
            if (name.endsWith(u".lock"_s))
                continue;
            qputenv("WAYLAND_DISPLAY", name.toUtf8());
            return true;
        }
        return false;
    }

    bool swayIpcSocket() {
        const QStringList sockets = QDir(runtime).entryList({u"sway-ipc.*.sock"_s}, QDir::System | QDir::Files);
        if (sockets.isEmpty())
            return false;
        swaySocket = runtime + QLatin1Char('/') + sockets.constFirst();
        return true;
    }

    QString swayLogText(const QString &why) const {
        QFile log(swayLog);
        if (!log.open(QIODevice::ReadOnly))
            return why;
        return why + u"\n"_s + QString::fromUtf8(log.readAll());
    }

    void stopProcess(QProcess &process) {
        if (process.state() == QProcess::NotRunning)
            return;
        QSignalSpy finished(&process, &QProcess::finished);
        process.terminate();
        if (!finished.wait(Kivi::kTimings.ipc.reply)) {
            process.kill();
            finished.wait(Kivi::kTimings.ipc.reply);
        }
    }

    bool pushLayout(const QString &layout, const QString &variant) {
        if (variant == u"dvorak"_s)
            return swaymsg(u"input * xkb_layout us"_s) && swaymsg(u"input * xkb_variant dvorak"_s);
        if (layout == u"us"_s) {
            return swaymsg(u"input * xkb_layout us"_s) && swaymsg(u"input * xkb_variant dvorak"_s)
                   && swaymsg(u"input * xkb_variant \"\""_s);
        }
        const QString quoted = layout.contains(QLatin1Char(',')) ? u"\"%1\""_s.arg(layout) : layout;
        return swaymsg(u"input * xkb_variant \"\""_s) && swaymsg(u"input * xkb_layout %1"_s.arg(quoted));
    }

    QProcess sway;
    QProcess keyboard;
    QProcess bus;
    QProcessEnvironment busEnvironment;
    QString runtime;
    QString swaySocket;
    QString swayLog;
};

} // namespace support
