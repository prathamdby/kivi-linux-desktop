#include "desktop/compositor/kde.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>

namespace kivi::desktop {

namespace {

// KWin's activeOutputName method has no change signal. The script reports the
// same output name when the active screen changes.
const char kScript[] = R"JS(
var last = "";
function report() {
    var screen = workspace.activeScreen;
    var name = screen ? String(screen.name) : "";
    if (name === last)
        return;
    last = name;
    callDBus("%1", "/io/github/prathamdby/kivi/Output", "io.github.prathamdby.kivi.OutputReport", "Changed", name);
}
workspace.windowActivated.connect(report);
workspace.screensChanged.connect(report);
workspace.currentDesktopChanged.connect(report);
workspace.cursorPosChanged.connect(report);
report();
)JS";

} // namespace

KdeCompositor::KdeCompositor() {
    connect(&m_report, &OutputReport::reported, this, [this](const QString &name) { setOutput(name); });
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(QStringLiteral("/io/github/prathamdby/kivi/Output"), &m_report,
                       QDBusConnection::ExportScriptableSlots);
    bus.connect(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"),
                QStringLiteral("activeOutputChanged"), this, SLOT(onActiveOutput(QString)));

    m_watcher.setConnection(bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration);
    m_watcher.addWatchedService(QStringLiteral("org.kde.KWin"));
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        ask();
        tryScript();
    });
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        m_scriptLoaded = false;
        setOutput({});
    });
    if (bus.isConnected() && bus.interface() && bus.interface()->isServiceRegistered(QStringLiteral("org.kde.KWin"))) {
        ask();
        tryScript();
    }
}

KdeCompositor::~KdeCompositor() {
    if (m_scriptLoaded) {
        QDBusMessage unload = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"),
            QStringLiteral("unloadScript"));
        unload << m_plugin;
        QDBusConnection::sessionBus().asyncCall(unload);
    }
    QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/io/github/prathamdby/kivi/Output"));
}

void KdeCompositor::ask() {
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"),
                                                          QStringLiteral("org.kde.KWin"),
                                                          QStringLiteral("activeOutputName"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pending) {
        const QDBusPendingReply<QString> reply = *pending;
        pending->deleteLater();
        if (reply.isValid())
            setOutput(reply.value());
    });
}

void KdeCompositor::tryScript() {
    if (m_scriptLoaded || !m_directory.isValid())
        return;
    const QString path = m_directory.filePath(QStringLiteral("output.js"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QString::fromUtf8(kScript).arg(QDBusConnection::sessionBus().baseService()).toUtf8());
    file.close();
    m_plugin = QStringLiteral("kivi-output-%1").arg(QCoreApplication::applicationPid());

    QDBusMessage load = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                                                       QStringLiteral("org.kde.kwin.Scripting"),
                                                       QStringLiteral("loadScript"));
    load << path << m_plugin;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(load), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pending) {
        const QDBusPendingReply<int> reply = *pending;
        pending->deleteLater();
        if (!reply.isValid() || reply.value() < 0)
            return;
        m_scriptLoaded = true;
        QDBusMessage run = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting/Script%1").arg(reply.value()),
            QStringLiteral("org.kde.kwin.Script"), QStringLiteral("run"));
        QDBusConnection::sessionBus().asyncCall(run);
    });
}

void KdeCompositor::setOutput(const QString &name) {
    if (name == m_output)
        return;
    m_output = name;
    emit focusedOutputChanged();
}

std::unique_ptr<Compositor> makeKdeCompositor() {
    return std::make_unique<KdeCompositor>();
}

} // namespace kivi::desktop
