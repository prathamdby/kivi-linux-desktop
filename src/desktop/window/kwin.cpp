#include "desktop/window/compositors.h"

#include "core/timings.h"
#include "desktop/loop.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusInterface>
#include <QDBusReply>
#include <QTemporaryDir>
#include <QFile>

namespace kivi::desktop {

namespace {

// Receives what the script reports. Only KWin may report.
class KWinReport : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.prathamdby.kivi.WindowReport")

public:
    std::optional<FocusedWindow> window;
    bool reported = false;

public slots:
    Q_SCRIPTABLE void Update(const QString &id, const QString &appId, const QString &title, int pid) {
        const QString sender = message().service();
        const QDBusConnection bus = connection();
        const QString owner =
            bus.interface() ? bus.interface()->serviceOwner(QStringLiteral("org.kde.KWin")) : QString();
        if (sender.isEmpty() || owner.isEmpty() || (sender != owner && sender != QStringLiteral("org.kde.KWin")))
            return;
        reported = true;
        if (id.isEmpty()) {
            window.reset();
            return;
        }
        window = FocusedWindow{appId, title, id, pid};
    }
};

const char kScript[] = R"JS(
var watched = null;
function report() {
    var w = workspace.activeWindow;
    callDBus("%1", "/io/github/prathamdby/kivi/Window", "io.github.prathamdby.kivi.WindowReport", "Update",
             w ? String(w.internalId) : "", w ? String(w.resourceClass) : "", w ? String(w.caption) : "",
             w && w.pid ? w.pid : 0);
}
function follow() {
    if (watched) watched.captionChanged.disconnect(report);
    watched = workspace.activeWindow;
    if (watched) watched.captionChanged.connect(report);
    report();
}
workspace.windowActivated.connect(follow);
follow();
)JS";

class KWinTracker : public WindowTracker {
public:
    ~KWinTracker() override {
        QDBusInterface scripting(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                                 QStringLiteral("org.kde.kwin.Scripting"));
        scripting.setTimeout(Kivi::kTimings.desktop.kwinReply);
        scripting.call(QStringLiteral("unloadScript"), m_plugin);
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/io/github/prathamdby/kivi/Window"));
    }

    bool load() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/io/github/prathamdby/kivi/Window"), &m_report,
                                QDBusConnection::ExportScriptableSlots))
            return false;
        const QString path = m_directory.filePath(QStringLiteral("window.js"));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        file.write(QString::fromUtf8(kScript).arg(bus.baseService()).toUtf8());
        file.close();

        m_plugin = QStringLiteral("kivi-window-%1").arg(QCoreApplication::applicationPid());
        QDBusInterface scripting(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                                 QStringLiteral("org.kde.kwin.Scripting"));
        scripting.setTimeout(Kivi::kTimings.desktop.kwinReply);
        scripting.call(QStringLiteral("unloadScript"), m_plugin);
        const QDBusReply<int> loaded = scripting.call(QStringLiteral("loadScript"), path, m_plugin);
        if (!loaded.isValid() || loaded.value() < 0)
            return false;
        QDBusInterface script(QStringLiteral("org.kde.KWin"),
                              QStringLiteral("/Scripting/Script%1").arg(loaded.value()),
                              QStringLiteral("org.kde.kwin.Script"));
        script.setTimeout(Kivi::kTimings.desktop.kwinReply);
        script.call(QStringLiteral("run"));
        // The first report proves that KWin runs it.
        return waitUntil([this] { return m_report.reported; }, Kivi::kTimings.desktop.kwinReport);
    }

    std::optional<FocusedWindow> current() override {
        serveNow();
        return m_report.window;
    }
    Identity identity() const override { return Identity::Full; }

private:
    KWinReport m_report;
    QTemporaryDir m_directory;
    QString m_plugin;
};

} // namespace

std::unique_ptr<WindowTracker> makeKWinTracker() {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QStringLiteral("org.kde.KWin")))
        return nullptr;
    auto tracker = std::make_unique<KWinTracker>();
    if (!tracker->load())
        return nullptr;
    return tracker;
}

} // namespace kivi::desktop

#include "desktop/window/kwin.moc"
