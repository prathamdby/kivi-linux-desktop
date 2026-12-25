// Sends Kivi's real keys to real windows on a headless sway, because wtype
// exits 0 even when an app ignores the keys.
#include "platform.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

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

bool write(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString missingTool() {
    for (const char *tool : {"sway", "swaymsg", "Xwayland", "wtype", "wl-copy", "wl-paste", "foot", "python3"}) {
        if (QStandardPaths::findExecutable(QString::fromLatin1(tool)).isEmpty())
            return QString::fromLatin1(tool);
    }
    for (const char *version : {"3.0", "4.0"}) {
        const QString script = QStringLiteral("import gi; gi.require_version('Gtk', '%1'); from gi.repository import Gtk");
        if (!succeeds(QStringLiteral("python3"), {QStringLiteral("-c"), script.arg(QLatin1String(version))}))
            return QStringLiteral("python-gobject with GTK ") + QLatin1String(version);
    }
    return QString();
}

// A QLineEdit that reports the same state file as keys_target.py.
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

} // namespace

class KeysTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QProcess m_sway;
    QProcess m_keyboard;
    std::unique_ptr<QProcess> m_target;
    QByteArray m_display;

    QJsonObject state() const {
        return QJsonDocument::fromJson(read(m_dir.filePath(QStringLiteral("state.json")))).object();
    }
    QString text() const { return state().value(QStringLiteral("text")).toString(); }
    int returns() const { return state().value(QStringLiteral("returns")).toInt(); }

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

    void apps() {
        QTest::addColumn<QString>("app");
        for (const char *app : {"gtk3", "gtk3-xwayland", "gtk4", "qt", "qt-xwayland", "terminal"})
            QTest::newRow(app) << QString::fromLatin1(app);
    }

    // Opens a focused window and makes the fake hyprctl describe it, so Kivi
    // picks the terminal shortcuts the way it does on a real desktop.
    void open(const QString &app) {
        const QString stateFile = m_dir.filePath(QStringLiteral("state.json"));
        QFile::remove(stateFile);
        const QByteArray window = QJsonDocument(QJsonObject{
                                                    {"class", app == QLatin1String("terminal") ? "foot" : "keys-target"},
                                                    {"title", "keys-target"},
                                                    {"address", "0x1"},
                                                    {"pid", 1},
                                                })
                                      .toJson();
        QVERIFY(write(m_dir.filePath(QStringLiteral("window.json")), window));

        const QString script = QFINDTESTDATA("keys_target.py");
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("wayland"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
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
            args = {QStringLiteral("--config"), m_dir.filePath(QStringLiteral("foot.ini")),
                    QStringLiteral("--title"), QStringLiteral("keys-target"),
                    QStringLiteral("python3"), script, app, stateFile};
        }
        m_target->setProcessEnvironment(environment);
        m_target->start(program, args);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(stateFile) && targetFocused(), 15000);
        // The window is mapped before the toolkit has finished taking the keyboard.
        QTest::qWait(500);
    }

private slots:
    void initTestCase() {
        // Nothing here may type into the desktop the tests were started from.
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        const QString missing = missingTool();
        if (!missing.isEmpty()) {
            if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
                QFAIL(qPrintable(QStringLiteral("missing ") + missing));
            QSKIP(qPrintable(QStringLiteral("missing ") + missing));
        }
        QVERIFY(m_dir.isValid());

        QVERIFY(write(m_dir.filePath(QStringLiteral("hyprctl")),
                      "#!/bin/sh\ncat '" + m_dir.filePath(QStringLiteral("window.json")).toUtf8() + "'\n"));
        QVERIFY(QFile::setPermissions(m_dir.filePath(QStringLiteral("hyprctl")),
                                      QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        qputenv("PATH", m_dir.path().toUtf8() + ':' + qgetenv("PATH"));

        // foot needs a selection for its own copy action, and headless sway has
        // no pointer to make one, so Ctrl+Shift+C copies the first line instead.
        QVERIFY(write(m_dir.filePath(QStringLiteral("foot.ini")),
                      "[key-bindings]\nclipboard-copy=none\n"
                      "pipe-visible=[sh -c \"head -n 1 | tr -d '\\\\n' | wl-copy\"] Control+Shift+c\n"));

        const QString displayFile = m_dir.filePath(QStringLiteral("display"));
        QVERIFY(write(m_dir.filePath(QStringLiteral("sway.conf")),
                      "xwayland enable\nexec echo $DISPLAY > " + displayFile.toUtf8() + "\n"));
        qputenv("XDG_RUNTIME_DIR", m_dir.path().toUtf8());
        qputenv("WLR_BACKENDS", "headless");
        qputenv("WLR_RENDERER", "pixman");
        qputenv("WLR_LIBINPUT_NO_DEVICES", "1");
        m_sway.setStandardOutputFile(m_dir.filePath(QStringLiteral("sway.log")));
        m_sway.setStandardErrorFile(m_dir.filePath(QStringLiteral("sway.err")));
        m_sway.start(QStringLiteral("sway"), {QStringLiteral("-c"), m_dir.filePath(QStringLiteral("sway.conf"))});
        QTRY_VERIFY2_WITH_TIMEOUT(read(displayFile).endsWith('\n'),
                                  read(m_dir.filePath(QStringLiteral("sway.err"))).constData(), 15000);
        m_display = read(displayFile).trimmed();
        const QDir runtime(m_dir.path());
        const QStringList ipc = runtime.entryList({QStringLiteral("sway-ipc.*.sock")}, QDir::System);
        const QStringList wayland = runtime.entryList({QStringLiteral("wayland-?")}, QDir::System);
        QVERIFY(!ipc.isEmpty() && !wayland.isEmpty());
        qputenv("SWAYSOCK", runtime.filePath(ipc.first()).toUtf8());
        qputenv("WAYLAND_DISPLAY", wayland.first().toUtf8());

        // A real seat always has a keyboard; without one the first key is lost.
        m_keyboard.start(QStringLiteral("wtype"), {QStringLiteral("-M"), QStringLiteral("shift"),
                                                  QStringLiteral("-m"), QStringLiteral("shift"),
                                                  QStringLiteral("-s"), QStringLiteral("3600000")});
        QVERIFY(m_keyboard.waitForStarted());
    }

    void cleanup() {
        if (!m_target)
            return;
        m_target->terminate();
        if (!m_target->waitForFinished(3000))
            m_target->kill();
        m_target.reset();
    }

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
        QVERIFY(pasteToActiveApp(QStringLiteral("pasted by kivi"), true).ok);
        QTRY_COMPARE_WITH_TIMEOUT(text(), QStringLiteral("pasted by kivi"), 3000);
    }

    void pressEnter_data() { apps(); }
    void pressEnter() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        PasteOptions options;
        options.submit = true;
        options.allowTerminalSubmit = true;
        options.allowUnverifiedFocus = true;
        QCOMPARE(pasteToActiveApp(QString(), true, activeWindow(), false, options).code, QStringLiteral("sent"));
        QTRY_COMPARE_WITH_TIMEOUT(returns(), 1, 3000);

        QVERIFY(pasteToActiveApp(QStringLiteral("sent by kivi"), true, activeWindow(), false, options).submitted);
        QTRY_COMPARE_WITH_TIMEOUT(returns(), 2, 3000);
        QCOMPARE(text(), QStringLiteral("sent by kivi"));
    }

    void copySelection_data() { apps(); }
    void copySelection() {
        QFETCH(QString, app);
        open(app);
        if (QTest::currentTestFailed())
            return;
        // Empty, because capture currently mistakes older clipboard text for
        // the selection when the app is slow to copy.
        QVERIFY(succeeds(QStringLiteral("wl-copy"), {QStringLiteral("--clear")}));
        QCOMPARE(captureClipboardSelection(activeWindow(), 3000), QStringLiteral("selected"));
    }
};

int main(int argc, char **argv) {
    if (argc == 3 && qstrcmp(argv[1], "--qt-target") == 0)
        return runQtTarget(argc, argv);
    QApplication app(argc, argv);
    KeysTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "keys_tests.moc"
