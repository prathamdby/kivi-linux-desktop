// Keys from makeWtypeKeys and makeXtestKeys, into real windows on a private
// sway or Xvfb. The window identity is faked; the keys and clipboard are not.
#include "desktop/input/wtype.h"
#include "desktop/paste.h"
#include "desktop/wayland/connection.h"
#include "desktop/wayland/data_control.h"
#include "desktop/x11/clipboard.h"
#include "desktop/x11/connection.h"
#include "desktop/x11/keys.h"

#include "support/fake_desktop.h"

#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTest>

#include <linux/input-event-codes.h>

#include <memory>

using namespace kivi::desktop;

namespace {

bool succeeds(const QString &program, const QStringList &args, QByteArray *output = nullptr) {
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(10000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return false;
    if (output)
        *output = process.readAllStandardOutput();
    return true;
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString missingTool(std::initializer_list<const char *> tools) {
    for (const char *tool : tools) {
        if (QStandardPaths::findExecutable(QString::fromLatin1(tool)).isEmpty())
            return QString::fromLatin1(tool);
    }
    return {};
}

void skipIfMissing(const QString &tool) {
    if (tool.isEmpty())
        return;
    const QString why = QStringLiteral("missing ") + tool;
    if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
        QFAIL(qPrintable(why));
    QSKIP(qPrintable(why));
}

void isolate() {
    qunsetenv("WAYLAND_DISPLAY");
    qunsetenv("DISPLAY");
    qunsetenv("SWAYSOCK");
    qunsetenv("DBUS_SESSION_BUS_ADDRESS");
}

FocusedWindow described(const char *app) {
    FocusedWindow window;
    window.appId = QString::fromLatin1(app);
    window.title = QStringLiteral("keys-target");
    window.id = QStringLiteral("0x1");
    window.pid = 1;
    return window;
}

class SteadyWindows : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return shown; }
    Identity identity() const override { return Identity::Full; }
    std::optional<FocusedWindow> shown;
};

class ClearReader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        return Kivi::SensitiveFocus::Clear;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }
};

PasteTimings live() {
    PasteTimings timings;
    timings.sensitiveFocus = 30;
    timings.readersQuiet = 30;
    timings.readersMax = 250;
    timings.keyRelease = 200;
    timings.modifierRelease = 20;
    timings.confirm = 2000;
    timings.settle = 40;
    return timings;
}

int runQtTarget(int argc, char **argv) {
    QApplication app(argc, argv);
    const QString path = app.arguments().at(2);
    QLineEdit edit(QStringLiteral("selected"));
    int returns = 0;
    const auto save = [&] {
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(QJsonObject{{"text", edit.text()}, {"returns", returns}}).toJson());
            file.commit();
        }
    };
    QObject::connect(&edit, &QLineEdit::textChanged, save);
    QObject::connect(&edit, &QLineEdit::returnPressed, [&] {
        ++returns;
        save();
    });
    edit.setWindowTitle(QStringLiteral("keys-target"));
    edit.show();
    edit.selectAll();
    save();
    return app.exec();
}

class TypingSession : public QObject {
public:
    QJsonObject state() const {
        return QJsonDocument::fromJson(readFile(m_dir.filePath(QStringLiteral("state.json")))).object();
    }
    QString text() const { return state().value(QStringLiteral("text")).toString(); }
    int returns() const { return state().value(QStringLiteral("returns")).toInt(); }

protected:
    QTemporaryDir m_dir;
    std::unique_ptr<QProcess> m_target;
    SteadyWindows m_windows;
    ClearReader m_reader;

    void stopTarget() {
        if (!m_target)
            return;
        m_target->terminate();
        if (!m_target->waitForFinished(3000))
            m_target->kill();
        m_target.reset();
    }
};

class WtypeArgumentTests : public QObject {
    Q_OBJECT

private slots:
    void returnMatchesTheOldChord() {
        QCOMPARE(wtypeArguments({}, QStringLiteral("Return"), KEY_ENTER).join(' '), support::returnKeyArgs());
    }

    void pasteChordCarriesThePadding() {
        const QStringList args = wtypeArguments({QStringLiteral("ctrl")}, QStringLiteral("v"), KEY_V);
        QVERIFY(args.contains(QStringLiteral("VoidSymbol")));
        QCOMPARE(args.at(args.indexOf(QStringLiteral("-k")) + 1), QStringLiteral("v"));
        QCOMPARE(args.mid(args.indexOf(QStringLiteral("-M")), 2),
                 QStringList({QStringLiteral("-M"), QStringLiteral("ctrl")}));
        QCOMPARE(args.size(), (KEY_V - 1) * 2 + 8);
    }
};

class SwayTypingTests : public TypingSession {
    Q_OBJECT

    QProcess m_sway;
    QProcess m_keyboard;
    QByteArray m_display;

    bool targetFocused() const {
        QByteArray tree;
        if (!succeeds(QStringLiteral("swaymsg"), {QStringLiteral("-t"), QStringLiteral("get_tree")}, &tree))
            return false;
        QList<QJsonObject> nodes{QJsonDocument::fromJson(tree).object()};
        while (!nodes.isEmpty()) {
            const QJsonObject node = nodes.takeLast();
            if (node.value(QStringLiteral("focused")).toBool())
                return node.value(QStringLiteral("name")).toString() == QLatin1String("keys-target");
            for (const char *key : {"nodes", "floating_nodes"}) {
                for (const QJsonValue &child : node.value(QLatin1String(key)).toArray())
                    nodes.append(child.toObject());
            }
        }
        return false;
    }

    void open(const QString &app) {
        const QString stateFile = m_dir.filePath(QStringLiteral("state.json"));
        QFile::remove(stateFile);
        const QString script = QStringLiteral(KIVI_TEST_DATA_DIR "/keys_target.py");
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("wayland"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
        environment.insert(QStringLiteral("WAYLAND_DISPLAY"), QString::fromUtf8(qgetenv("WAYLAND_DISPLAY")));
        m_target = std::make_unique<QProcess>();
        m_target->setProcessChannelMode(QProcess::ForwardedChannels);
        QString program = QStringLiteral("python3");
        QStringList args{script, app, stateFile};
        if (app == QLatin1String("gtk3-xwayland")) {
            environment.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("x11"));
            environment.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(m_display));
            args = {script, QStringLiteral("gtk3"), stateFile};
        } else if (app.startsWith(QLatin1String("qt"))) {
            if (app == QLatin1String("qt-xwayland")) {
                environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("xcb"));
                environment.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(m_display));
            }
            program = QCoreApplication::applicationFilePath();
            args = {QStringLiteral("--qt-target"), stateFile};
        } else if (app == QLatin1String("terminal")) {
            program = QStringLiteral("foot");
            args = {QStringLiteral("--config"), m_dir.filePath(QStringLiteral("foot.ini")), QStringLiteral("--title"),
                    QStringLiteral("keys-target"), QStringLiteral("python3"), script, app, stateFile};
        }
        m_target->setProcessEnvironment(environment);
        m_target->start(program, args);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(stateFile) && targetFocused(), 15000);
        QTest::qWait(500);
        m_windows.shown = described(app == QLatin1String("terminal") ? "foot" : "keys-target");
    }

    void apps() {
        QTest::addColumn<QString>("app");
        for (const char *app : {"gtk3", "gtk3-xwayland", "gtk4", "qt", "qt-xwayland", "terminal"})
            QTest::newRow(app) << QString::fromLatin1(app);
    }

private slots:
    void initTestCase() {
        isolate();
        const QString missing = missingTool({"sway", "swaymsg", "Xwayland", "wtype", "wl-copy", "wl-paste", "foot",
                                              "python3"});
        if (!missing.isEmpty()) {
            skipIfMissing(missing);
            return;
        }
        for (const char *version : {"3.0", "4.0"}) {
            const QString script =
                QStringLiteral("import gi; gi.require_version('Gtk', '%1'); from gi.repository import Gtk");
            if (!succeeds(QStringLiteral("python3"), {QStringLiteral("-c"), script.arg(QLatin1String(version))}))
                skipIfMissing(QStringLiteral("python-gobject with GTK ") + QLatin1String(version));
        }
        QVERIFY(m_dir.isValid());
        QVERIFY(support::write(m_dir.filePath(QStringLiteral("foot.ini")),
                                "[key-bindings]\nclipboard-copy=none\n"
                                "pipe-visible=[sh -c \"head -n 1 | tr -d '\\\\n' | wl-copy\"] Control+Shift+c\n"));
        const QString displayFile = m_dir.filePath(QStringLiteral("display"));
        QFile::setPermissions(m_dir.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        const QString runtime = m_dir.path();
        QVERIFY(support::write(m_dir.filePath(QStringLiteral("sway.conf")),
                                "xwayland enable\nexec echo $DISPLAY > " + displayFile.toUtf8() + "\n"));
        qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
        qputenv("HOME", m_dir.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", m_dir.filePath(QStringLiteral("config")).toUtf8());
        qputenv("WLR_BACKENDS", "headless");
        qputenv("WLR_RENDERER", "pixman");
        qputenv("WLR_LIBINPUT_NO_DEVICES", "1");
        m_sway.setStandardErrorFile(m_dir.filePath(QStringLiteral("sway.err")));
        m_sway.start(QStringLiteral("sway"), {QStringLiteral("-c"), m_dir.filePath(QStringLiteral("sway.conf"))});
        QTRY_VERIFY2_WITH_TIMEOUT(readFile(displayFile).endsWith('\n'),
                                  readFile(m_dir.filePath(QStringLiteral("sway.err"))).constData(), 15000);
        m_display = readFile(displayFile).trimmed();
        const QDir folder(runtime);
        const QStringList ipc = folder.entryList({QStringLiteral("sway-ipc.*.sock")}, QDir::System);
        const QStringList wayland = folder.entryList({QStringLiteral("wayland-?")}, QDir::System);
        QVERIFY(!ipc.isEmpty() && !wayland.isEmpty());
        qputenv("SWAYSOCK", folder.filePath(ipc.first()).toUtf8());
        qputenv("WAYLAND_DISPLAY", wayland.first().toUtf8());
        m_keyboard.start(QStringLiteral("wtype"), {QStringLiteral("-M"), QStringLiteral("shift"), QStringLiteral("-m"),
                                                   QStringLiteral("shift"), QStringLiteral("-s"),
                                                   QStringLiteral("3600000")});
        QVERIFY(m_keyboard.waitForStarted());
    }

    void cleanup() { stopTarget(); }

    void cleanupTestCase() {
        for (QProcess *process : {&m_keyboard, &m_sway}) {
            process->terminate();
            if (process->state() != QProcess::NotRunning && !process->waitForFinished(3000))
                process->kill();
        }
    }

    void paste_data() { apps(); }
    void paste() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        auto connection = WaylandConnection::open();
        QVERIFY(connection);
        auto clipboard = makeDataControlClipboard(*connection);
        QVERIFY(clipboard);
        auto keys = makeWtypeKeys();
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        Delivery delivery;
        delivery.text = QStringLiteral("pasted by kivi");
        delivery.target = m_windows.shown;
        QVERIFY(paster.deliver(delivery).ok);
        QTRY_COMPARE_WITH_TIMEOUT(text(), QStringLiteral("pasted by kivi"), 3000);
    }

    void pressEnter_data() { apps(); }
    void pressEnter() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        auto keys = makeWtypeKeys();
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        Delivery enter;
        enter.target = m_windows.shown;
        enter.pressReturn = true;
        enter.allowTerminalReturn = true;
        enter.allowUnverifiedFocus = true;
        QVERIFY(paster.deliver(enter).submitted);
        QTRY_COMPARE_WITH_TIMEOUT(returns(), 1, 3000);

        Delivery sent = enter;
        sent.text = QStringLiteral("sent by kivi");
        QVERIFY(paster.deliver(sent).submitted);
        QTRY_COMPARE_WITH_TIMEOUT(returns(), 2, 3000);
        QCOMPARE(text(), QStringLiteral("sent by kivi"));
    }

    void copySelection_data() { apps(); }
    void copySelection() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        auto connection = WaylandConnection::open();
        auto clipboard = makeDataControlClipboard(*connection);
        auto keys = makeWtypeKeys();
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        QVERIFY(clipboard->own(textFormats(QStringLiteral("before"))));
        const CopyProbe probe = paster.copySelection(*m_windows.shown, true, 3000);
        QCOMPARE(probe.outcome, CopyProbe::Text);
        QCOMPARE(probe.text, QStringLiteral("selected"));
    }
};

class X11TypingTests : public TypingSession {
    Q_OBJECT

    QProcess m_xvfb;
    QProcess m_openbox;
    QByteArray m_display;

    void open(const QString &app) {
        const QString stateFile = m_dir.filePath(QStringLiteral("state.json"));
        QFile::remove(stateFile);
        const QString script = QStringLiteral(KIVI_TEST_DATA_DIR "/keys_target.py");
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
        environment.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(m_display));
        m_target = std::make_unique<QProcess>();
        m_target->setProcessChannelMode(QProcess::ForwardedChannels);
        QString program = QStringLiteral("python3");
        QStringList args{script, app, stateFile};
        if (app == QLatin1String("qt")) {
            environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("xcb"));
            program = QCoreApplication::applicationFilePath();
            args = {QStringLiteral("--qt-target"), stateFile};
        } else if (app == QLatin1String("terminal")) {
            program = QStringLiteral("xterm");
            args = {QStringLiteral("-T"), QStringLiteral("keys-target"), QStringLiteral("-xrm"),
                    QStringLiteral("XTerm*VT100.translations: #override Ctrl Shift <Key>V: insert-selection(CLIPBOARD)"),
                    QStringLiteral("-e"), QStringLiteral("python3"), script, app, stateFile};
        } else {
            environment.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("x11"));
        }
        m_target->setProcessEnvironment(environment);
        m_target->start(program, args);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(stateFile), 15000);
        succeeds(QStringLiteral("xdotool"), {QStringLiteral("search"), QStringLiteral("--name"),
                                              QStringLiteral("keys-target"), QStringLiteral("windowactivate")});
        QTest::qWait(400);
        m_windows.shown = described(app == QLatin1String("terminal") ? "xterm" : "keys-target");
    }

private slots:
    void initTestCase() {
        isolate();
        skipIfMissing(missingTool({"Xvfb", "xterm", "python3", "xdotool"}));
        if (!succeeds(QStringLiteral("python3"),
                      {QStringLiteral("-c"),
                       QStringLiteral("import gi; gi.require_version('Gtk', '3.0'); from gi.repository import Gtk")}))
            skipIfMissing(QStringLiteral("python-gobject with GTK 3.0"));
        QVERIFY(m_dir.isValid());
        qputenv("HOME", m_dir.path().toUtf8());
        for (int number = 40; number < 80; ++number) {
            if (QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number)))
                continue;
            m_display = QByteArray(":") + QByteArray::number(number);
            m_xvfb.start(QStringLiteral("Xvfb"), {QString::fromUtf8(m_display), QStringLiteral("-screen"),
                                                  QStringLiteral("0"), QStringLiteral("1280x720x24"),
                                                  QStringLiteral("-nolisten"), QStringLiteral("tcp"),
                                                  QStringLiteral("-noreset")});
            QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number))
                                         || m_xvfb.state() == QProcess::NotRunning,
                                     8000);
            if (QFile::exists(QStringLiteral("/tmp/.X11-unix/X%1").arg(number)))
                break;
            m_display.clear();
        }
        QVERIFY(!m_display.isEmpty());
        qputenv("DISPLAY", m_display);
        if (!QStandardPaths::findExecutable(QStringLiteral("openbox")).isEmpty()) {
            m_openbox.setProcessEnvironment([&] {
                QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
                environment.insert(QStringLiteral("DISPLAY"), QString::fromUtf8(m_display));
                environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
                return environment;
            }());
            m_openbox.start(QStringLiteral("openbox"));
            QVERIFY(m_openbox.waitForStarted());
        }
    }

    void cleanup() { stopTarget(); }

    void cleanupTestCase() {
        for (QProcess *process : {&m_openbox, &m_xvfb}) {
            process->terminate();
            if (process->state() != QProcess::NotRunning && !process->waitForFinished(3000))
                process->kill();
        }
    }

    void paste_data() {
        QTest::addColumn<QString>("app");
        for (const char *app : {"gtk3", "qt", "terminal"})
            QTest::newRow(app) << QString::fromLatin1(app);
    }

    void paste() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        auto connection = X11Connection::open();
        QVERIFY(connection);
        auto clipboard = makeX11Clipboard(*connection);
        auto keys = makeXtestKeys(*connection);
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        Delivery delivery;
        delivery.text = QStringLiteral("pasted by kivi");
        delivery.target = m_windows.shown;
        const DeliveryResult result = paster.deliver(delivery);
        QVERIFY2(result.ok, qPrintable(result.error.english()));
        QTRY_COMPARE_WITH_TIMEOUT(text(), QStringLiteral("pasted by kivi"), 3000);
    }

    void pressEnter_data() { paste_data(); }

    void pressEnter() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        auto keys = makeXtestKeys(*connection);
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        Delivery enter;
        enter.target = m_windows.shown;
        enter.pressReturn = true;
        enter.allowTerminalReturn = true;
        QVERIFY(paster.deliver(enter).submitted);
        QTRY_COMPARE_WITH_TIMEOUT(returns(), 1, 3000);
    }

    // Alt or Super coming up with nothing in between would open a menu.
    void releasedAltIsNotALoneTap() {
        skipIfMissing(missingTool({"xdotool"}));
        auto connection = X11Connection::open();
        QVERIFY(connection);
        // Every key comes here, whichever window the window manager focuses.
        const auto grabbed = [&] {
            xcb_grab_keyboard_reply_t *reply = xcb_grab_keyboard_reply(
                connection->get(),
                xcb_grab_keyboard(connection->get(), 0, connection->root(), XCB_CURRENT_TIME, XCB_GRAB_MODE_ASYNC,
                                  XCB_GRAB_MODE_ASYNC),
                nullptr);
            const bool ok = reply && reply->status == XCB_GRAB_STATUS_SUCCESS;
            std::free(reply);
            return ok;
        };
        QTRY_VERIFY(grabbed());
        QList<std::pair<int, int>> seen;
        connection->listen([&](const xcb_generic_event_t *event) {
            const int type = event->response_type & ~0x80;
            if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE)
                seen.append({type, reinterpret_cast<const xcb_key_press_event_t *>(event)->detail});
        });
        auto keys = makeXtestKeys(*connection);
        QVERIFY(succeeds(QStringLiteral("xdotool"), {QStringLiteral("keydown"), QStringLiteral("Alt_L")}));
        QTRY_COMPARE(seen.size(), 1);
        const int alt = seen.first().second;
        keys->releaseModifiers();
        // The events came in while the release waited for the server.
        QTRY_VERIFY((connection->dispatch(), seen.contains({XCB_KEY_RELEASE, alt})));
        QCOMPARE(seen.size(), 4);
        QCOMPARE(seen.at(1).first, int(XCB_KEY_PRESS));
        QVERIFY(seen.at(1).second != alt);
        QCOMPARE(keys->modifiersHeld(), std::optional<bool>(false));
    }

    // As on Windows, a modifier still down is let go so the paste lands.
    void heldAltIsLetGoAndPastes() {
        if (QStandardPaths::findExecutable(QStringLiteral("xdotool")).isEmpty())
            skipIfMissing(QStringLiteral("xdotool"));
        open(QStringLiteral("gtk3"));
        if (QTest::currentTestFailed())
            return;
        auto connection = X11Connection::open();
        auto clipboard = makeX11Clipboard(*connection);
        auto keys = makeXtestKeys(*connection);
        Paster paster(*clipboard, *keys, m_windows, m_reader, live());
        QVERIFY(succeeds(QStringLiteral("xdotool"), {QStringLiteral("keydown"), QStringLiteral("alt")}));
        Delivery delivery;
        delivery.text = QStringLiteral("pasted over alt");
        delivery.target = m_windows.shown;
        const DeliveryResult result = paster.deliver(delivery);
        succeeds(QStringLiteral("xdotool"), {QStringLiteral("keyup"), QStringLiteral("alt")});
        QVERIFY2(result.ok, qPrintable(result.error.english()));
        QTRY_COMPARE_WITH_TIMEOUT(text(), QStringLiteral("pasted over alt"), 3000);
    }
};

} // namespace

int main(int argc, char **argv) {
    if (argc == 3 && qstrcmp(argv[1], "--qt-target") == 0)
        return runQtTarget(argc, argv);
    QApplication app(argc, argv);
    WtypeArgumentTests arguments;
    int status = QTest::qExec(&arguments, argc, argv);
    SwayTypingTests sway;
    status |= QTest::qExec(&sway, argc, argv);
    X11TypingTests x11;
    status |= QTest::qExec(&x11, argc, argv);
    return status;
}

#include "desktop_typing_tests.moc"
