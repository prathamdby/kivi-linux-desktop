#pragma once

#include "fake_portal.h"
#include "private_bus.h"

#include "desktop/portal/remote_desktop.h"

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

#include <xkbcommon/xkbcommon.h>

#include <cstdlib>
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

// The keymap a compositor would report for this layout.
inline QByteArray compileKeymap(const char *layout, const char *variant, const char *options = "") {
    xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    const xkb_rule_names names{"evdev", "pc105", layout, variant, options};
    xkb_keymap *keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    char *text = keymap ? xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1) : nullptr;
    const QByteArray out(text);
    free(text);
    xkb_keymap_unref(keymap);
    xkb_context_unref(context);
    return out;
}

// A private session bus with a fake portal on it. Nothing here talks to a real
// desktop.
class PortalRig {
public:
    FakePortal portal;
    QByteArray keymap;

    bool start(QString *error) {
        runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtime.isEmpty() || !QFileInfo(runtime).isDir()) {
            *error = u"private runtime dir was not prepared"_s;
            return false;
        }
        useLayout("us");
        if (keymap.isEmpty()) {
            *error = u"the US keymap did not compile"_s;
            return false;
        }
        return startBus(error) && portal.start(error);
    }

    void stop() {
        waitUntil([this] { return portal.readersDone(); }, Kivi::kTimings.desktop.ownClipboardWrite);
        if (QDBusConnection::sessionBus().isConnected())
            QDBusConnection::sessionBus().unregisterService(kPortalService);
        stopProcess(bus);
    }

    void useLayout(const char *layout, const char *variant = "", const char *options = "") {
        keymap = compileKeymap(layout, variant, options);
    }

    kivi::desktop::PortalBackends openBackends(bool clipboard = true) {
        return kivi::desktop::makePortalBackends([this] { return keymap; }, clipboard,
                                                 {kPortalDialogMs, kPortalIdleMs});
    }

private:
    bool startBus(QString *error) {
        const QString address = u"unix:path="_s + runtime + u"/bus"_s;
        QSignalSpy started(&bus, &QProcess::started);
        bus.start(u"dbus-daemon"_s, privateBusArguments(runtime) << u"--address="_s + address);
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

    QProcess bus;
    QString runtime;
};

} // namespace support
