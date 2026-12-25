// Kivi: voice dictation with your Sarvam account on the Linux desktop.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QQuickWindow>
#include <QScreen>
#include <QSocketNotifier>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

#include <LayerShellQt/Window>

#include "ui/backend.h"
#include "core/timings.h"
#include "ipc/control.h"
#include "service/daemon.h"
#include "core/paths.h"
#include "ui/pill.h"
#include "desktop/platform.h"
#include "desktop/screencontext.h"
#include "ui/theme.h"
#include "ui/translator.h"

namespace {

int g_quitSignalPipe[2] = {-1, -1};

void quitSignalHandler(int) {
    const char byte = 1;
    if (g_quitSignalPipe[1] >= 0)
        (void)::write(g_quitSignalPipe[1], &byte, 1);
}

void installQuitSignalHandlers(QCoreApplication &app) {
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_quitSignalPipe) != 0) {
        g_quitSignalPipe[0] = g_quitSignalPipe[1] = -1;
        return;
    }
    auto *notifier = new QSocketNotifier(g_quitSignalPipe[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [notifier] {
        char byte = 0;
        (void)::read(g_quitSignalPipe[0], &byte, 1);
        notifier->setEnabled(false);
        QCoreApplication::quit();
    });
    struct sigaction action {};
    action.sa_handler = quitSignalHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    ::sigaction(SIGTERM, &action, nullptr);
    ::sigaction(SIGINT, &action, nullptr);
}

void setAppIdentity(QCoreApplication &app) {
    app.setApplicationName(QStringLiteral("kivi"));
    app.setApplicationVersion(QStringLiteral(KIVI_VERSION));
}

void loadBrandFonts(QGuiApplication &app) {
    for (const char *path : {":/fonts/kivireading-500.ttf", ":/fonts/kivireading-600.ttf", ":/fonts/kivireading-700.ttf",
                             ":/fonts/petrona-semibold.ttf", ":/fonts/spacegrotesk-medium.ttf",
                             ":/fonts/spacegrotesk-semibold.ttf"}) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(path));
    }
    QFont font;
    font.setFamilies({QStringLiteral("Kivi Reading"), QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans")});
    app.setFont(font);
}

void printJson(const QJsonObject &object) {
    QTextStream out(stdout);
    out << QJsonDocument(object).toJson(QJsonDocument::Indented);
}

void printUsage() {
    QTextStream out(stdout);
    out << "Usage: kivi [--version] [--help] [--status]\n"
        << "       kivi --dictation <start|stop|toggle|cancel>\n"
        << "       kivi --edit [start|stop|toggle|cancel]\n"
        << "       kivi --context-preview [app-class window-title pid]\n"
        << "       kivi --selection-preview\n"
        << "       kivi --clipboard-capture\n"
        << "       kivi --daemon\n"
        << "\n"
        << "With no arguments, kivi opens its window and connects to the background service.\n";
}

int runClipboardCapture() {
    const QByteArray state = qgetenv("CLIPBOARD_STATE");
    if (state == "sensitive" || state == "clear" || state == "nil")
        return 0;

    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly))
        return 0;

    constexpr qint64 kMaxBytes = 200000;
    QByteArray data;
    char chunk[8192];
    while (data.size() <= kMaxBytes) {
        const qint64 want = qMin<qint64>(sizeof(chunk), kMaxBytes + 1 - data.size());
        if (want <= 0)
            break;
        const qint64 read = input.read(chunk, want);
        if (read <= 0)
            break;
        data.append(chunk, static_cast<int>(read));
    }
    if (data.size() > kMaxBytes)
        return 0;

    const QString text = QString::fromUtf8(data);
    if (text.trimmed().isEmpty())
        return 0;

    KiviControl::requestSync(QStringLiteral("clipboard_record"),
                             {{QStringLiteral("text"), text}, {QStringLiteral("source"), QStringLiteral("general")}},
                             nullptr, Kivi::kTimings.app.clipboardCapture);
    return 0;
}

int runCli(QCoreApplication &app, const QStringList &args) {
    if (args.contains(QStringLiteral("--version"))) {
        QTextStream(stdout) << "kivi " << app.applicationVersion() << '\n';
        return 0;
    }
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        printUsage();
        return 0;
    }
    if (args.contains(QStringLiteral("--daemon"))) {
        KiviDaemon daemon;
        if (!daemon.listen())
            return 0;
        daemon.prewarmCues();
        installQuitSignalHandlers(app);
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--pill")});
        return app.exec();
    }
    const int dictationIndex = args.indexOf(QStringLiteral("--dictation"));
    if (dictationIndex >= 0) {
        const QString command = dictationIndex + 1 < args.size() ? args.at(dictationIndex + 1) : QString();
        if (command == QLatin1String("stop") || command == QLatin1String("cancel")) {
            // Nothing to stop is success: Omarchy may call stop without a take.
            KiviControl::requestSync(command, {}, nullptr, Kivi::kTimings.app.silentStop);
            return 0;
        }
        if (command == QLatin1String("start") || command == QLatin1String("toggle")) {
            QString error;
            if (!KiviControl::ensureDaemon(&error)) {
                QTextStream(stderr) << error << '\n';
                return 1;
            }
            bool ok = false;
            const QJsonObject response = KiviControl::requestSync(command, {}, &ok, Kivi::kTimings.app.dictationReply);
            if (!ok) {
                QTextStream(stderr) << response.value(QStringLiteral("error")).toString(QStringLiteral("Request failed."))
                                    << '\n';
                return 1;
            }
            return 0;
        }
        QTextStream(stderr) << "Usage: kivi --dictation <start|stop|toggle|cancel>\n";
        return 2;
    }
    const int editIndex = args.indexOf(QStringLiteral("--edit"));
    if (editIndex >= 0) {
        const QString command = editIndex + 1 < args.size() ? args.at(editIndex + 1) : QStringLiteral("toggle");
        if (command == QLatin1String("stop") || command == QLatin1String("cancel")) {
            KiviControl::requestSync(command == QLatin1String("stop") ? QStringLiteral("edit_stop")
                                                                     : QStringLiteral("edit_cancel"),
                                     {}, nullptr, Kivi::kTimings.app.silentStop);
            return 0;
        }
        if (command == QLatin1String("start") || command == QLatin1String("toggle")) {
            QString error;
            if (!KiviControl::ensureDaemon(&error)) {
                QTextStream(stderr) << error << '\n';
                return 1;
            }
            bool ok = false;
            const QJsonObject response = KiviControl::requestSync(
                command == QLatin1String("start") ? QStringLiteral("edit_start") : QStringLiteral("edit_toggle"),
                {}, &ok, Kivi::kTimings.app.editReply);
            if (!ok) {
                QTextStream(stderr) << response.value(QStringLiteral("error")).toString(QStringLiteral("Request failed."))
                                    << '\n';
                return 1;
            }
            return 0;
        }
        QTextStream(stderr) << "Usage: kivi --edit [start|stop|toggle|cancel]\n";
        return 2;
    }
    if (args.contains(QStringLiteral("--selection-preview"))) {
        const ActiveWindow window = activeWindow();
        Kivi::ScreenTarget target;
        target.pid = window.pid;
        target.appClass = window.className;
        target.appName = window.className;
        target.windowTitle = window.title;
        QString selected = Kivi::captureSelectedText(target, Kivi::kTimings.desktop.selectedText);
        if (selected.isEmpty())
            selected = captureClipboardSelection(window, Kivi::kTimings.desktop.copySelection);
        printJson(QJsonObject{{QStringLiteral("app"), window.className},
                              {QStringLiteral("selected"), selected}});
        return 0;
    }
    const int previewIndex = args.indexOf(QStringLiteral("--context-preview"));
    if (previewIndex >= 0) {
        Kivi::ScreenTarget target;
        if (previewIndex + 1 < args.size() && !args.at(previewIndex + 1).startsWith(QLatin1String("--"))) {
            target.appClass = args.at(previewIndex + 1);
            target.appName = target.appClass;
            if (previewIndex + 2 < args.size())
                target.windowTitle = args.at(previewIndex + 2);
            if (previewIndex + 3 < args.size())
                target.pid = args.at(previewIndex + 3).toLongLong();
        } else {
            const ActiveWindow window = activeWindow();
            target.pid = window.pid;
            target.appClass = window.className;
            target.appName = window.className;
            target.windowTitle = window.title;
        }
        printJson(Kivi::screenContextJson(Kivi::captureScreenContext(target)));
        return 0;
    }
    if (args.contains(QStringLiteral("--status"))) {
        QString error;
        if (!KiviControl::ensureDaemon(&error)) {
            QTextStream(stderr) << error << '\n';
            return 1;
        }
        bool ok = false;
        const QJsonObject response = KiviControl::requestSync(QStringLiteral("status"), {}, &ok, Kivi::kTimings.app.statusReply);
        if (!ok) {
            QTextStream(stderr) << response.value(QStringLiteral("error")).toString(QStringLiteral("Request failed."))
                                << '\n';
            return 1;
        }
        printJson(response.value(QStringLiteral("result")).toObject());
        return 0;
    }
    printUsage();
    return 2;
}

int runGui(QGuiApplication &app) {
    app.setDesktopFileName(QStringLiteral("kivi"));
    loadBrandFonts(app);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("kivi"), QIcon(QStringLiteral(":/brand/kivi-app-icon.png"))));
    QQuickStyle::setStyle(QStringLiteral("Material"));

    QString daemonError;
    KiviControl::ensureDaemon(&daemonError);

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    QObject::connect(&backend, &Backend::changed, &theme,
                     [&theme, &backend] { theme.setAppearance(backend.appearance()); });
    backend.keepServiceRunning(KiviControl::startDaemon);
    backend.connectToDaemon();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split(QLatin1Char('x'));
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
            window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(Kivi::kTimings.app.previewFirstKey + i * Kivi::kTimings.app.previewKeyGap, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCROLL")) {
            const qreal scrollY = qEnvironmentVariable("OMARCHY_LOOK_SCROLL").toDouble();
            QTimer::singleShot(Kivi::kTimings.app.previewFirstKey + keys.size() * Kivi::kTimings.app.previewKeyGap + Kivi::kTimings.app.previewKeyGap, &app, [&engine, scrollY] {
                auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
                if (!window)
                    return;
                auto visibleInTree = [](QQuickItem *start) {
                    for (QQuickItem *current = start; current; current = current->parentItem()) {
                        if (!current->isVisible())
                            return false;
                    }
                    return true;
                };
                auto visit = [&](auto &&self, QQuickItem *item) -> void {
                    if (item->property("contentY").isValid()
                        && item->property("contentHeight").isValid()
                        && visibleInTree(item)) {
                        const qreal maximum =
                            qMax<qreal>(0, item->property("contentHeight").toReal() - item->height());
                        item->setProperty("contentY", qMin(scrollY, maximum));
                    }
                    for (QQuickItem *child : item->childItems())
                        self(self, child);
                };
                visit(visit, window->contentItem());
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                              : Kivi::kTimings.app.previewShot;
        QTimer::singleShot(Kivi::kTimings.app.previewFirstKey + keys.size() * Kivi::kTimings.app.previewKeyGap + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}

QScreen *activePillScreen() {
    QProcess hypr;
    hypr.start(QStringLiteral("hyprctl"), {QStringLiteral("monitors"), QStringLiteral("-j")});
    if (hypr.waitForFinished(Kivi::kTimings.app.focusedScreen)) {
        const QJsonArray monitors = QJsonDocument::fromJson(hypr.readAllStandardOutput()).array();
        for (const QJsonValue &value : monitors) {
            const QJsonObject monitor = value.toObject();
            if (!monitor.value(QStringLiteral("focused")).toBool())
                continue;
            const QString name = monitor.value(QStringLiteral("name")).toString();
            for (QScreen *screen : QGuiApplication::screens()) {
                if (screen && screen->name() == name)
                    return screen;
            }
        }
    }
    if (QScreen *primary = QGuiApplication::primaryScreen())
        return primary;
    const QList<QScreen *> screens = QGuiApplication::screens();
    return screens.isEmpty() ? nullptr : screens.constFirst();
}

int runPill(QGuiApplication &app) {
    app.setDesktopFileName(QStringLiteral("kivi"));
    app.setQuitOnLastWindowClosed(false);
    KiviPaths::ensureDir(KiviPaths::runtimeDir());

    QLockFile lock(KiviPaths::runtimeDir() + QStringLiteral("/pill.lock"));
    lock.setStaleLockTime(Kivi::kTimings.app.pillLockStale);
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < Kivi::kTimings.app.pillLock) {
        if (lock.tryLock(Kivi::kTimings.app.pillLockTry))
            break;
        QThread::msleep(Kivi::kTimings.app.pillLockPause);
    }
    if (!lock.isLocked())
        return 0;

    Backend backend;
    backend.connectToDaemon();

    QQuickView view;
    view.setColor(Qt::transparent);
    view.setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus
                  | Qt::WindowTransparentForInput);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    view.setSource(QUrl(QStringLiteral("qrc:/Pill.qml")));
    if (view.status() == QQuickView::Error)
        return 1;

    LayerShellQt::Window *layer = nullptr;
    if (QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive)) {
        layer = LayerShellQt::Window::get(&view);
        if (layer) {
            layer->setLayer(LayerShellQt::Window::LayerTop);
            layer->setScope(QStringLiteral("kivi-pill"));
            layer->setExclusiveZone(0);
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            layer->setActivateOnShow(false);
            layer->setWantsToBeOnActiveScreen(true);
        }
    }

    QScreen *screen = activePillScreen();
    bool everConnected = false;
    bool mapped = false;
    QString appliedPosition;
    double appliedScale = -1.0;

    auto remap = [&]() {
        const double scale = backend.pillScale();
        const QSize size = KiviPill::windowSize(scale);
        view.resize(size);
        if (layer)
            layer->setDesiredSize(size);
        const bool top = backend.pillPosition() == QLatin1String("top");
        const int screenWidth = screen ? screen->geometry().width() : 1920;
        const QMargins margins = KiviPill::layerMargins(scale, top, screenWidth);
        if (layer) {
            LayerShellQt::Window::Anchors anchors;
            anchors.setFlag(LayerShellQt::Window::AnchorLeft);
            anchors.setFlag(top ? LayerShellQt::Window::AnchorTop : LayerShellQt::Window::AnchorBottom);
            layer->setAnchors(anchors);
            layer->setMargins(margins);
        } else if (screen) {
            const QRect geometry = screen->geometry();
            const int y = top ? geometry.y() + margins.top()
                              : geometry.y() + geometry.height() - margins.bottom() - size.height();
            view.setPosition(geometry.x() + margins.left(), y);
        }
        if (mapped)
            view.hide();
        view.show();
        mapped = true;
        appliedPosition = backend.pillPosition();
        appliedScale = scale;
    };

    // Keep the transparent layer surface mapped so showing the pill on a
    // keypress is a QML opacity change rather than a compositor round-trip.
    remap();

    QLocalSocket hyprEvents;
    QByteArray hyprBuffer;
    const QByteArray signature = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!signature.isEmpty()) {
        hyprEvents.connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/hypr/")
                                   + QString::fromLatin1(signature) + QStringLiteral("/.socket2.sock"));
        QObject::connect(&hyprEvents, &QLocalSocket::readyRead, &app, [&] {
            hyprBuffer.append(hyprEvents.readAll());
            int newline = -1;
            while ((newline = hyprBuffer.indexOf('\n')) >= 0) {
                const QByteArray line = hyprBuffer.left(newline).trimmed();
                hyprBuffer.remove(0, newline + 1);
                if (!line.startsWith("focusedmon>>"))
                    continue;
                const QString name = QString::fromUtf8(line.mid(12));
                for (QScreen *candidate : QGuiApplication::screens()) {
                    if (candidate && candidate->name() == name) {
                        if (candidate != screen) {
                            screen = candidate;
                            remap();
                        }
                        break;
                    }
                }
            }
        });
    }

    auto update = [&]() {
        if (backend.connected()) {
            everConnected = true;
        } else if (everConnected) {
            QCoreApplication::quit();
            return;
        }
        const double scale = backend.pillScale();
        if (!qFuzzyCompare(appliedScale, scale) || appliedPosition != backend.pillPosition())
            remap();
    };

    QObject::connect(&backend, &Backend::changed, &app, [&] { update(); });
    QTimer::singleShot(Kivi::kTimings.app.pillGiveUp, &app, [&] {
        if (!everConnected)
            QCoreApplication::quit();
    });
    update();
    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList args;
    args.reserve(argc - 1);
    for (int i = 1; i < argc; ++i)
        args.append(QString::fromLocal8Bit(argv[i]));

    if (args.contains(QStringLiteral("--clipboard-capture"))) {
        QCoreApplication app(argc, argv);
        setAppIdentity(app);
        return runClipboardCapture();
    }

    if (args.contains(QStringLiteral("--pill"))) {
        QGuiApplication app(argc, argv);
        setAppIdentity(app);
        return runPill(app);
    }

    const bool cli = args.contains(QStringLiteral("--daemon")) || args.contains(QStringLiteral("--dictation"))
                     || args.contains(QStringLiteral("--clipboard-capture"))
                     || args.contains(QStringLiteral("--edit")) || args.contains(QStringLiteral("--selection-preview"))
                     || args.contains(QStringLiteral("--context-preview")) || args.contains(QStringLiteral("--status"))
                     || args.contains(QStringLiteral("--version")) || args.contains(QStringLiteral("--help"))
                     || args.contains(QStringLiteral("-h"));

    if (cli) {
        QCoreApplication app(argc, argv);
        setAppIdentity(app);
        return runCli(app, args);
    }

    QGuiApplication app(argc, argv);
    setAppIdentity(app);
    return runGui(app);
}
