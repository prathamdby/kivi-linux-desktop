// Runs the built `kivi`: options, exit codes and output, with and without a
// running service.

#include <QImage>
#include <QLockFile>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QtTest>

#include <csignal>

#include "support/atspi.h"
#include "support/golden.h"

using namespace support;

namespace {

struct Ran {
    int code = -1;
    QByteArray out;
    QByteArray err;
};

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The environment a user's shell would give `kivi`, pointed at a test profile.
// `display` is a private X server. Offscreen has no pill surface.
QProcessEnvironment shell(const QString &dir, const QByteArray &display = {}) {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    QDir().mkpath(dir + "/xdg");
    QFile::setPermissions(dir + "/xdg", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    environment.insert("XDG_RUNTIME_DIR", dir + "/xdg");
    environment.insert("LC_ALL", "C.UTF-8");
    environment.remove("WAYLAND_DISPLAY");
    environment.remove("DISPLAY");
    environment.remove("HYPRLAND_INSTANCE_SIGNATURE");
    if (!display.isEmpty()) {
        environment.insert("DISPLAY", QString::fromUtf8(display));
        environment.insert("QT_QPA_PLATFORM", "xcb");
        // Xvfb has no GLX, and the pill's scene graph aborts without one.
        environment.insert("QT_QUICK_BACKEND", "software");
    }
    return environment;
}

// A private X server, because the pill attaches only on X11 or layer-shell.
class PillDisplay {
public:
    ~PillDisplay() { stop(); }

    bool start() {
        if (QStandardPaths::findExecutable(QStringLiteral("Xvfb")).isEmpty())
            return false;
        const int first = 150 + static_cast<int>(QCoreApplication::applicationPid() % 20);
        for (int n = first; n < first + 30; ++n) {
            const QString socket = QStringLiteral("/tmp/.X11-unix/X%1").arg(n);
            if (QFile::exists(socket))
                continue;
            m_process.setStandardErrorFile(QProcess::nullDevice());
            m_process.start(QStringLiteral("Xvfb"),
                            {QStringLiteral(":%1").arg(n), QStringLiteral("-screen"), QStringLiteral("0"),
                             QStringLiteral("1280x720x24"), QStringLiteral("-nolisten"), QStringLiteral("tcp"),
                             QStringLiteral("-ac")});
            if (!m_process.waitForStarted(2000))
                return false;
            for (int i = 0; i < 50 && m_process.state() == QProcess::Running && !QFile::exists(socket); ++i)
                QThread::msleep(20);
            if (m_process.state() == QProcess::Running && QFile::exists(socket)) {
                m_display = QByteArray(":") + QByteArray::number(n);
                return true;
            }
            m_process.kill();
            m_process.waitForFinished(1000);
        }
        return false;
    }

    QByteArray display() const { return m_display; }

private:
    void stop() {
        if (m_process.state() == QProcess::NotRunning)
            return;
        m_process.terminate();
        if (!m_process.waitForFinished(1000))
            m_process.kill();
        m_process.waitForFinished(1000);
    }

    QProcess m_process;
    QByteArray m_display;
};

// Output goes to files, because a service `kivi` starts keeps them open. The
// wait processes events, so a service running in this test can answer.
Ran runKivi(const QString &dir, const QStringList &args, const QByteArray &input = {},
         const QProcessEnvironment &environment = {}) {
    static int number = 0;
    const QString base = dir + "/ran-" + QString::number(++number);
    write(base + ".in", input);
    QProcess process;
    process.setProcessEnvironment(environment.isEmpty() ? shell(dir) : environment);
    process.setStandardInputFile(base + ".in");
    process.setStandardOutputFile(base + ".out");
    process.setStandardErrorFile(base + ".err");
    process.start(KIVI_TEST_BINARY, args);
    Ran ran;
    if (!QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, 15000)) {
        process.kill();
        process.waitForFinished();
        return ran;
    }
    ran.code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    ran.out = read(base + ".out");
    ran.err = read(base + ".err");
    return ran;
}

QJsonObject line(const QStringList &args, const Ran &ran) {
    return {{"run", "kivi " + args.join(' ')},
            {"exit", ran.code},
            {"stdout", QString::fromUtf8(ran.out)},
            {"stderr", QString::fromUtf8(ran.err)}};
}

bool alive(qint64 pid) {
    const QByteArray stat = read(QStringLiteral("/proc/%1/stat").arg(pid));
    return !stat.isEmpty() && !stat.mid(stat.lastIndexOf(')') + 2).startsWith('Z');
}

qint64 holder(const QString &lockFile) {
    qint64 pid = 0;
    QString host, application;
    return QLockFile(lockFile).getLockInfo(&pid, &host, &application) && alive(pid) ? pid : 0;
}

// Ends the service and pill that a `kivi` run started in this profile.
bool stopStarted(const QString &dir) {
    for (const char *lock : {"/run/control.sock.lock", "/run/pill.lock"}) {
        const qint64 pid = holder(dir + lock);
        if (!pid || pid == QCoreApplication::applicationPid())
            continue;
        ::kill(static_cast<pid_t>(pid), SIGTERM);
        if (!QTest::qWaitFor([&] { return !alive(pid); }, 5000)) {
            ::kill(static_cast<pid_t>(pid), SIGKILL);
            return false;
        }
    }
    return true;
}

// A profile with the stand-in desktop tools and no running service.
struct Profile : DaemonHarness {
    Profile() { writeFakeDesktopTools(dir.path() + "/bin", dir.path()); }
    ~Profile() { stopStarted(dir.path()); }
};

QStringList words(const char *text) { return QString::fromLatin1(text).split(' ', Qt::SkipEmptyParts); }

} // namespace

#define REQUIRE_PILL_DISPLAY() \
    do { \
        if (m_pill.display().isEmpty()) { \
            if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY")) \
                QFAIL("missing Xvfb"); \
            QSKIP("missing Xvfb"); \
        } \
    } while (false)

class IpcCliTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        if (!m_pill.start() && qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
            QFAIL("Xvfb did not start");
    }

    void versionIsTheProjects() {
        Profile profile;
        const Ran ran = runKivi(profile.dir.path(), {"--version"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(ran.err, QByteArray());
    }

    void commandsThatStartNothing() {
        REQUIRE_PILL_DISPLAY();
        Profile profile;
        const QString dir = profile.dir.path();
        const QProcessEnvironment environment = shell(dir, m_pill.display());
        QJsonArray runs;
        for (const char *args : {"--help", "-h", "--dictation stop", "--dictation cancel", "--dictation",
                                 "--dictation bogus", "--edit stop", "--edit cancel", "--edit bogus",
                                 "--clipboard-capture", "--pill"}) {
            const bool pill = QLatin1String(args) == QLatin1String("--pill");
            runs.append(line(words(args), runKivi(dir, words(args), "copied", pill ? environment : shell(dir))));
            QVERIFY2(!QFile::exists(dir + "/run/control.sock"), args);
        }
        QString problem;
        QVERIFY2(matchesGolden("cli_without_service", runs, &problem), qPrintable(problem));
    }

    void commandsThatStartTheService() {
        REQUIRE_PILL_DISPLAY();
        QJsonArray runs;
        for (const char *args : {"--status", "--dictation start", "--dictation toggle", "--edit", "--edit start",
                                 "--edit toggle"}) {
            Profile profile;
            const QString dir = profile.dir.path();
            const Ran ran = runKivi(dir, words(args), {}, shell(dir, m_pill.display()));
            runs.append(Normalizer(dir)(line(words(args), ran)));
            QTRY_VERIFY2(holder(dir + "/run/control.sock.lock"), args);
            QTRY_VERIFY2(holder(dir + "/run/pill.lock"), args);
            QVERIFY2(stopStarted(dir), args);
        }
        QString problem;
        QVERIFY2(matchesGolden("cli_starts_service", runs, &problem), qPrintable(problem));
    }

    void commandsWithARunningService() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        const QString dir = harness.dir.path();
        QVERIFY(writeFakeSelection(dir));
        QVERIFY(harness.quietSettings(false));
        const auto phase = [&] { return harness.state().value("phase").toString(); };
        QJsonArray runs;
        const auto run = [&](const char *args, const char *then, const QByteArray &input = {}) {
            harness.service.sawContext = false;
            runs.append(line(words(args), runKivi(dir, words(args), input)));
            return QTest::qWaitFor([&] { return phase() == then; }, 4000);
        };

        QVERIFY(run("--status", "idle"));
        QVERIFY(run("--dictation start", "listening"));
        QVERIFY(run("--dictation cancel", "idle"));
        QVERIFY(run("--dictation toggle", "listening"));
        QVERIFY(run("--dictation toggle", "finishing"));
        QVERIFY(run("--dictation cancel", "idle"));
        QVERIFY(run("--dictation start", "listening"));
        QVERIFY(run("--dictation stop", "finishing"));
        QVERIFY(run("--dictation cancel", "idle"));
        QVERIFY(run("--edit start", "listening"));
        QVERIFY(run("--edit stop", "finishing"));
        QVERIFY(run("--edit cancel", "idle"));
        QVERIFY(run("--edit", "listening"));
        QVERIFY(run("--edit cancel", "idle"));
        QVERIFY(run("--edit toggle", "listening"));
        QVERIFY(run("--edit cancel", "idle"));
        QVERIFY(run("--daemon", "idle"));
        QString problem;
        QVERIFY2(matchesGolden("cli_with_service", runs, &problem), qPrintable(problem));
    }

    void clipboardCaptureRecordsACopy() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        const QString dir = harness.dir.path();
        QVERIFY(harness.call("settings_set", {{"settings", QJsonObject{{"clipboardHistory", true}}}}));
        QProcessEnvironment sensitive = shell(dir);
        sensitive.insert("CLIPBOARD_STATE", "sensitive");
        QCOMPARE(runKivi(dir, {"--clipboard-capture"}, "a password", sensitive).code, 0);
        QCOMPARE(runKivi(dir, {"--clipboard-capture"}, "   \n").code, 0);
        QCOMPARE(runKivi(dir, {"--clipboard-capture"}, QByteArray(200001, 'a')).code, 0);
        QCOMPARE(runKivi(dir, {"--clipboard-capture"}, "copied elsewhere").code, 0);
        QJsonObject response;
        QVERIFY(harness.call("clipboard_get", {}, &response));
        const QJsonArray rows = response.value("result").toObject().value("rows").toArray();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toObject().value("text").toString(), QString("copied elsewhere"));
    }

    void previews() {
        Profile profile;
        const QString dir = profile.dir.path();
        QVERIFY(writeFakeSelection(dir));
        MockAtspiBus bus;
        QString error;
        QVERIFY2(bus.start(&error), qPrintable(error));
        QProcessEnvironment environment = shell(dir);
        environment.insert("DBUS_SESSION_BUS_ADDRESS", bus.address());
        QJsonArray runs;
        for (const QStringList &args : {QStringList{"--selection-preview"}, QStringList{"--context-preview"},
                                        QStringList{"--context-preview", "firefox", "Chat", "4242"}})
            runs.append(line(args, runKivi(dir, args, {}, environment)));
        QVERIFY(!QFile::exists(dir + "/run/control.sock"));
        QString problem;
        QVERIFY2(matchesGolden("cli_previews", runs, &problem), qPrintable(problem));
    }

    void windowOpens_data() {
        QTest::addColumn<QStringList>("args");
        QTest::newRow("no argument") << QStringList();
        QTest::newRow("unknown option") << QStringList{"--nope"};
    }

    void windowOpens() {
        QFETCH(QStringList, args);
        Profile profile;
        const QString dir = profile.dir.path();
        QProcessEnvironment environment = shell(dir);
        environment.insert("OMARCHY_LOOK_SCREENSHOT", dir + "/shot.png");
        environment.insert("OMARCHY_LOOK_SIZE", "900x700");
        environment.insert("OMARCHY_LOOK_DELAY_MS", "200");
        QCOMPARE(runKivi(dir, args, {}, environment).code, 0);
        QCOMPARE(QImage(dir + "/shot.png").size(), QSize(900, 700));
        QVERIFY(holder(dir + "/run/control.sock.lock"));
    }

    void pillLivesAsLongAsItsService() {
        REQUIRE_PILL_DISPLAY();
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        const QString dir = harness.dir.path();
        const QProcessEnvironment environment = shell(dir, m_pill.display());
        QProcess pill;
        pill.setProcessEnvironment(environment);
        pill.setStandardOutputFile(QProcess::nullDevice());
        pill.setStandardErrorFile(QProcess::nullDevice());
        pill.start(KIVI_TEST_BINARY, {"--pill"});
        QTRY_VERIFY(holder(dir + "/run/pill.lock"));
        const Ran second = runKivi(dir, {"--pill"}, {}, environment);
        QCOMPARE(second.code, 0);
        QCOMPARE(pill.state(), QProcess::Running);
        harness.daemon.reset();
        QTRY_COMPARE_WITH_TIMEOUT(pill.state(), QProcess::NotRunning, 8000);
        QCOMPARE(pill.exitCode(), 0);
    }

private:
    PillDisplay m_pill;
};

QTEST_GUILESS_MAIN(IpcCliTests)
#include "ipc_cli_tests.moc"
