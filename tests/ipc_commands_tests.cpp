// The commands that stay on this computer, and the replies the `kivi` command
// and the hotkeys rely on, recorded as tests/golden/<name>.json.

#include <QTimeZone>
#include <QtTest>

#include <csignal>

#include "store/history.h"

#include "take/wire.h"

#include "support/golden.h"

using namespace support;

namespace {

bool seedHistory(const QString &dataDir) {
    if (!QDir().mkpath(dataDir))
        return false;
    HistoryStore history(dataDir + "/history.sqlite");
    history.setOwner("user-1", "org-1", "workspace-1");
    int hour = 9;
    for (const char *text : {"Ship the build today.", "Lunch at one?", "Ship notes are ready."}) {
        TakeRecord record;
        record.id = QStringLiteral("take-%1").arg(hour);
        record.createdAt = QDateTime(QDate(2020, 6, 15), QTime(hour++, 0), QTimeZone::UTC);
        record.rawText = QString::fromLatin1(text).toLower();
        record.formattedText = QString::fromLatin1(text);
        record.appName = record.appClass = "firefox";
        record.durationMs = 1500;
        record.ownerId = "user-1";
        record.orgId = "org-1";
        record.workspaceId = "workspace-1";
        if (!history.add(record))
            return false;
    }
    return true;
}

void controlCommands(Recorder &recorder) {
    for (const char *command : {"status", "stop", "cancel", "edit_stop", "edit_cancel"})
        recorder.run(command, command);
    recorder.run("copy", "clipboard_record", {{"text", "copied text"}, {"source", "general"}});
    recorder.run("a handshake", "hello", {{"protocol", 2}, {"version", "9.9.9"}, {"role", "window"}});
    recorder.run("a shutdown", "shutdown");
}

QList<qint64> watcherPids(const QString &dir) {
    QList<qint64> pids;
    QFile file(dir + "/watchers");
    if (file.open(QIODevice::ReadOnly))
        while (!file.atEnd())
            pids << file.readLine().split(' ').first().toLongLong();
    return pids;
}

bool running(qint64 pid) { return ::kill(static_cast<pid_t>(pid), 0) == 0; }

} // namespace

class IpcCommandTests : public QObject {
    Q_OBJECT

private slots:
    void controlRepliesSignedOut() {
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        controlCommands(recorder);
        for (const char *command : {"start", "toggle", "edit_start", "edit_toggle"})
            recorder.run(command, command);
        VERIFY_GOLDEN(recorder, "control_signed_out");
    }

    void controlRepliesSignedIn() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        QVERIFY(writeFakeSelection(harness.dir.path()));
        QVERIFY(harness.quietSettings(false));
        harness.service.finalFor = [](const QJsonObject &) { return finalMessage("Hello there."); };
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        controlCommands(recorder);
        const auto speak = [&] {
            recorder.observe("speak", [&] {
                if (!QTest::qWaitFor([&] { return harness.service.client && harness.service.sawContext; }, 4000))
                    return false;
                harness.service.sawContext = false;
                harness.capture.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
                return true;
            });
        };
        recorder.run("start", "start");
        speak();
        recorder.run("stop", "stop");
        recorder.run("toggle on", "toggle");
        speak();
        recorder.run("toggle off", "toggle");
        recorder.run("start to cancel", "start");
        speak();
        recorder.run("cancel a take", "cancel");
        recorder.run("edit start", "edit_start");
        speak();
        recorder.run("edit cancel", "edit_cancel");
        recorder.run("edit toggle on", "edit_toggle");
        speak();
        recorder.run("edit stop", "edit_stop");
        VERIFY_GOLDEN(recorder, "control_signed_in");
    }

    void historyCommands() {
        DaemonHarness harness;
        QVERIFY(seedHistory(harness.dir.path() + "/data"));
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("all", "history_list");
        recorder.run("limited", "history_list", {{"limit", 1}});
        recorder.run("searched", "history_list", {{"query", "ship"}});
        recorder.run("searched with a limit", "history_list", {{"query", "ship"}, {"limit", 1}});
        recorder.run("no match", "history_list", {{"query", "zebra"}});
        recorder.run("delete one", "history_delete", {{"id", "take-10"}});
        recorder.run("clear", "history_clear");
        VERIFY_GOLDEN(recorder, "history");
    }

    void settingsChangeOneAtATime() {
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        const auto set = [&](const char *step, const QJsonObject &settings) {
            recorder.run(step, "settings_set", {{"settings", settings}});
        };
        set("sounds off", {{"sounds", false}});
        set("pill at the top", {{"pillPosition", "top"}});
        set("trigger words", {{"voiceSendTrigger", "  Send   It "}});
        set("unusable trigger", {{"voiceSendTrigger", " "}});
        set("out of range", {{"idleTimeoutSecs", 100000}, {"pillScale", 9}});
        recorder.run("no settings", "settings_set");
        VERIFY_GOLDEN(recorder, "settings");
    }

    void clipboardCommands() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("read while off", "clipboard_get");
        recorder.run("record while off", "clipboard_record", {{"text", "not kept"}});
        recorder.run("turn history on", "settings_set", {{"settings", QJsonObject{{"clipboardHistory", true}}}});
        recorder.run("record a copy", "clipboard_record", {{"text", "first copy"}});
        recorder.run("record a transcript", "clipboard_record", {{"text", "dictated"}, {"source", "kivi"}});
        recorder.run("unknown source", "clipboard_record", {{"text", "x"}, {"source", "other"}});
        recorder.run("no text", "clipboard_record", {{"source", "kivi"}});
        recorder.run("copy", "clipboard_copy", {{"text", "first copy"}, {"source", "general"}});
        QFile copied(harness.dir.path() + "/copied");
        QTRY_VERIFY(copied.exists() && copied.size() > 0);
        QVERIFY(copied.open(QIODevice::ReadOnly));
        QCOMPARE(copied.readAll(), QByteArray("first copy"));
        recorder.run("remove", "clipboard_remove", {{"text", "dictated"}});
        recorder.run("clear", "clipboard_clear");
        VERIFY_GOLDEN(recorder, "clipboard");
    }

    void clipboardWatcherFollowsTheSettings() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        const QString dir = harness.dir.path();
        const auto set = [&](const char *key, bool value) {
            return harness.call("settings_set", {{"settings", QJsonObject{{key, value}}}});
        };
        QVERIFY(set("clipboardHistory", true));
        QTRY_COMPARE(watcherPids(dir).size(), 1);
        QFile watchers(dir + "/watchers");
        QVERIFY(watchers.open(QIODevice::ReadOnly));
        QVERIFY(watchers.readLine().contains(" --type text --watch timeout 2s "));
        const auto stops = [&] {
            const qint64 pid = watcherPids(dir).last();
            return QTest::qWaitFor([&] { return !running(pid); }, 2000);
        };

        QVERIFY(set("clipboardHistory", false));
        QVERIFY(stops());
        QVERIFY(set("clipboardHistory", true));
        QTRY_COMPARE(watcherPids(dir).size(), 2);
        QVERIFY(running(watcherPids(dir).last()));
        QVERIFY(set("incognito", true));
        QVERIFY(stops());
        QVERIFY(set("incognito", false));
        QTRY_COMPARE(watcherPids(dir).size(), 3);
        QVERIFY(harness.call("sign_out"));
        QVERIFY(stops());
        QCOMPARE(watcherPids(dir).size(), 3);
    }
};

QTEST_GUILESS_MAIN(IpcCommandTests)
#include "ipc_commands_tests.moc"
