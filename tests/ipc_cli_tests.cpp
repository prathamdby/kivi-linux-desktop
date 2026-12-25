// Runs the built `kivi`: options, exit codes and output, with and without a
// running service.

#include <QImage>
#include <QLockFile>
#include <QProcess>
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
QProcessEnvironment shell(const QString &dir) {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    QDir().mkpath(dir + "/xdg");
    QFile::setPermissions(dir + "/xdg", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    environment.insert("XDG_RUNTIME_DIR", dir + "/xdg");
    environment.insert("LC_ALL", "C.UTF-8");
    environment.remove("WAYLAND_DISPLAY");
    environment.remove("DISPLAY");
    environment.remove("HYPRLAND_INSTANCE_SIGNATURE");
    return environment;
}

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

class IpcCliTests : public QObject {
    Q_OBJECT

private slots:
    void versionIsTheProjects() {
        Profile profile;
        const Ran ran = runKivi(profile.dir.path(), {"--version"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(ran.err, QByteArray());
    }

    void commandsThatStartNothing() {
        Profile profile;
        const QString dir = profile.dir.path();
        QJsonArray runs;
        for (const char *args : {"--help", "-h", "--dictation stop", "--dictation cancel", "--dictation",
                                 "--dictation bogus", "--edit stop", "--edit cancel", "--edit bogus",
                                 "--clipboard-capture", "--pill"}) {
            runs.append(line(words(args), runKivi(dir, words(args), "copied")));
            QVERIFY2(!QFile::exists(dir + "/run/control.sock"), args);
        }
        QString problem;
        QVERIFY2(matchesGolden("cli_without_service", runs, &problem), qPrintable(problem));
    }

    void commandsThatStartTheService() {
        QJsonArray runs;
        for (const char *args : {"--status", "--dictation start", "--dictation toggle", "--edit", "--edit start",
                                 "--edit toggle"}) {
            Profile profile;
            const QString dir = profile.dir.path();
            const Ran ran = runKivi(dir, words(args));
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
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        const QString dir = harness.dir.path();
        QProcess pill;
        pill.setProcessEnvironment(shell(dir));
        pill.setStandardOutputFile(QProcess::nullDevice());
        pill.setStandardErrorFile(QProcess::nullDevice());
        pill.start(KIVI_TEST_BINARY, {"--pill"});
        QTRY_VERIFY(holder(dir + "/run/pill.lock"));
        const Ran second = runKivi(dir, {"--pill"});
        QCOMPARE(second.code, 0);
        QCOMPARE(pill.state(), QProcess::Running);
        harness.daemon.reset();
        QTRY_COMPARE_WITH_TIMEOUT(pill.state(), QProcess::NotRunning, 8000);
        QCOMPARE(pill.exitCode(), 0);
    }
};

QTEST_GUILESS_MAIN(IpcCliTests)
#include "ipc_cli_tests.moc"
