// The command line: requests, stdout, stderr and exit code for every option.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <QTimer>
#include <QtTest>

#include <csignal>
#include <unistd.h>

#include "app/cli.h"
#include "ipc/server.h"

#include "support/files.h"

using namespace support;

namespace {

QByteArray usage() {
    return "Usage: kivi [--version] [--help] [--status]\n"
           "       kivi --dictation <start|stop|toggle|cancel>\n"
           "       kivi --edit [start|stop|toggle|cancel]\n"
           "       kivi --context-preview [app-class window-title pid]\n"
           "       kivi --selection-preview\n"
           "       kivi --clipboard-capture\n"
           "       kivi --daemon\n"
           "\n"
           "With no arguments, kivi opens its window and connects to the background service.\n";
}

QByteArray indented(const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Indented); }

class StdinFile {
public:
    explicit StdinFile(const QByteArray &data) {
        QVERIFY(m_file.open());
        QCOMPARE(m_file.write(data), data.size());
        m_file.flush();
        m_file.close();
        m_reopened = freopen(m_file.fileName().toLocal8Bit().constData(), "rb", stdin) != nullptr;
    }
    ~StdinFile() { freopen("/dev/null", "rb", stdin); }
    bool ok() const { return m_reopened; }

private:
    QTemporaryFile m_file;
    bool m_reopened = false;
};

class CapturedStreams {
public:
    CapturedStreams() {
        fflush(stdout);
        fflush(stderr);
        m_opened = m_out.open() && m_err.open();
        m_savedOut = ::dup(STDOUT_FILENO);
        m_savedErr = ::dup(STDERR_FILENO);
        ::dup2(m_out.handle(), STDOUT_FILENO);
        ::dup2(m_err.handle(), STDERR_FILENO);
    }
    ~CapturedStreams() { restore(); }

    void restore() {
        if (m_savedOut < 0)
            return;
        fflush(stdout);
        fflush(stderr);
        ::dup2(m_savedOut, STDOUT_FILENO);
        ::dup2(m_savedErr, STDERR_FILENO);
        ::close(m_savedOut);
        ::close(m_savedErr);
        m_savedOut = m_savedErr = -1;
    }

    bool ok() const { return m_opened && m_savedOut >= 0 && m_savedErr >= 0; }
    QByteArray out() { return read(m_out); }
    QByteArray err() { return read(m_err); }

private:
    static QByteArray read(QTemporaryFile &file) {
        fflush(stdout);
        fflush(stderr);
        const off_t pos = ::lseek(file.handle(), 0, SEEK_CUR);
        if (pos <= 0)
            return {};
        ::lseek(file.handle(), 0, SEEK_SET);
        QByteArray data(static_cast<int>(pos), '\0');
        const ssize_t got = ::read(file.handle(), data.data(), static_cast<size_t>(pos));
        data.resize(got < 0 ? 0 : static_cast<int>(got));
        return data;
    }

    QTemporaryFile m_out;
    QTemporaryFile m_err;
    int m_savedOut = -1;
    int m_savedErr = -1;
    bool m_opened = false;
};

struct Ran {
    std::optional<int> code;
    QByteArray out;
    QByteArray err;
};

Ran invoke(const QStringList &args, const kivi::app::Hooks &hooks = {}, const QByteArray *input = nullptr) {
    std::optional<StdinFile> redirected;
    if (input) {
        redirected.emplace(*input);
        if (!redirected->ok())
            return {};
    }
    CapturedStreams streams;
    if (!streams.ok())
        return {};
    Ran ran;
    ran.code = kivi::app::runCli(*QCoreApplication::instance(), args, hooks);
    ran.out = streams.out();
    ran.err = streams.err();
    return ran;
}

struct Profile {
    QTemporaryDir dir;
    ScopedEnv runtime;
    ScopedEnv socket;
    kivi::ipc::Server server;
    QList<QJsonObject> requests;

    Profile()
        : runtime("XDG_RUNTIME_DIR", (dir.path() + "/xdg").toUtf8()),
          socket("KIVI_SOCKET_PATH", (dir.path() + "/control.sock").toUtf8()) {
        QDir().mkpath(dir.path() + "/xdg");
        QFile::setPermissions(dir.path() + "/xdg", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    bool listen() { return server.listen(dir.path() + "/control.sock"); }

    void on(const QString &command, bool ok = true, const QJsonObject &result = {}, const QString &error = {}) {
        server.on(command, kivi::ipc::Access::Control,
                  [this, ok, result, error](const QJsonObject &request, Reply reply) {
                      requests.append(request);
                      reply(ok, result, ok ? Message{} : Message::text(error));
                  });
    }
};

void expectSilent(const Ran &ran, std::optional<int> code) {
    QCOMPARE(ran.code, code);
    QCOMPARE(ran.out, QByteArray());
    QCOMPARE(ran.err, QByteArray());
}

QString commandOf(const QJsonObject &request) { return request.value(QStringLiteral("command")).toString(); }

} // namespace

class AppCliTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setApplicationName(QStringLiteral("kivi"));
        QCoreApplication::setApplicationVersion(QStringLiteral(KIVI_TEST_VERSION));
    }

    void version() {
        Profile profile;
        const Ran ran = invoke({"--version"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(profile.requests.size(), 0);
    }

    void help() {
        Profile profile;
        for (const char *flag : {"--help", "-h"}) {
            const Ran ran = invoke({QString::fromLatin1(flag)});
            QCOMPARE(ran.code, 0);
            QCOMPARE(ran.out, usage());
            QCOMPARE(ran.err, QByteArray());
        }
        const Ran versionFirst = invoke({"--help", "--version"});
        QCOMPARE(versionFirst.code, 0);
        QCOMPARE(versionFirst.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(profile.requests.size(), 0);
    }

    void windowOrPill() {
        for (const QStringList &args : {QStringList{}, QStringList{"--nope"}, QStringList{"--pill"},
                                        QStringList{"--pill", "--version"}, QStringList{"--pill", "--status"}})
            QVERIFY(!kivi::app::isCommandLine(args));
    }

    void dictationAndEdit() {
        Profile profile;
        QVERIFY(profile.listen());
        for (const char *command : {"start", "stop", "toggle", "cancel", "edit_start", "edit_stop", "edit_toggle",
                                    "edit_cancel", "status"})
            profile.on(QString::fromLatin1(command));

        const auto sent = [&](const QStringList &args, const char *command) {
            profile.requests.clear();
            const Ran ran = invoke(args);
            expectSilent(ran, 0);
            QCOMPARE(profile.requests.size(), 1);
            QCOMPARE(commandOf(profile.requests.first()), QString::fromLatin1(command));
            QCOMPARE(profile.requests.first().value(QStringLiteral("id")).toInt(), 1);
            QCOMPARE(profile.requests.first().keys(), QStringList({QStringLiteral("command"), QStringLiteral("id")}));
        };
        sent({"--dictation", "start"}, "start");
        sent({"--dictation", "stop"}, "stop");
        sent({"--dictation", "toggle"}, "toggle");
        sent({"--dictation", "cancel"}, "cancel");
        sent({"--edit", "start"}, "edit_start");
        sent({"--edit", "stop"}, "edit_stop");
        sent({"--edit", "toggle"}, "edit_toggle");
        sent({"--edit", "cancel"}, "edit_cancel");
        sent({"--edit"}, "edit_toggle");
    }

    void badSubcommands() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran missing = invoke({"--dictation"});
        QCOMPARE(missing.code, 2);
        QCOMPARE(missing.err, QByteArray("Usage: kivi --dictation <start|stop|toggle|cancel>\n"));
        QCOMPARE(missing.out, QByteArray());
        const Ran bogus = invoke({"--dictation", "bogus"});
        QCOMPARE(bogus.code, 2);
        QCOMPARE(bogus.err, missing.err);
        const Ran editBogus = invoke({"--edit", "bogus"});
        QCOMPARE(editBogus.code, 2);
        QCOMPARE(editBogus.err, QByteArray("Usage: kivi --edit [start|stop|toggle|cancel]\n"));
        QCOMPARE(editBogus.out, QByteArray());
        QCOMPARE(profile.requests.size(), 0);
    }

    void refusedStartPrintsTheReason() {
        Profile profile;
        QVERIFY(profile.listen());
        const QString reason = QStringLiteral("Sign in with your Sarvam account first.");
        for (const char *command : {"start", "toggle", "edit_start", "edit_toggle"})
            profile.on(QString::fromLatin1(command), false, {}, reason);
        for (const QStringList &args : {QStringList{"--dictation", "start"}, QStringList{"--dictation", "toggle"},
                                        QStringList{"--edit", "start"}, QStringList{"--edit", "toggle"},
                                        QStringList{"--edit"}}) {
            profile.requests.clear();
            const Ran ran = invoke(args);
            QCOMPARE(ran.code, 1);
            QCOMPARE(ran.out, QByteArray());
            QCOMPARE(ran.err, QByteArray("Sign in with your Sarvam account first.\n"));
            QCOMPARE(profile.requests.size(), 1);
        }
    }

    void missingErrorPrintsRequestFailed() {
        Profile profile;
        QVERIFY(profile.listen());
        profile.on(QStringLiteral("start"), false);
        const Ran ran = invoke({"--dictation", "start"});
        QCOMPARE(ran.code, 1);
        QCOMPARE(ran.err, QByteArray("Request failed.\n"));
        QCOMPARE(ran.out, QByteArray());
    }

    void stopAndCancelNeedNoService() {
        Profile profile;
        for (const QStringList &args : {QStringList{"--dictation", "stop"}, QStringList{"--dictation", "cancel"},
                                        QStringList{"--edit", "stop"}, QStringList{"--edit", "cancel"}}) {
            QElapsedTimer timer;
            timer.start();
            const Ran ran = invoke(args);
            expectSilent(ran, 0);
            QVERIFY2(timer.elapsed() < 2000, qPrintable(args.join(' ')));
        }
        QCOMPARE(profile.requests.size(), 0);
    }

    void statusPrintsTheResult() {
        Profile profile;
        QVERIFY(profile.listen());
        const QJsonObject result{{QStringLiteral("signedIn"), false},
                                 {QStringLiteral("email"), QString()},
                                 {QStringLiteral("name"), QString()},
                                 {QStringLiteral("phase"), QStringLiteral("idle")},
                                 {QStringLiteral("partial"), QString()},
                                 {QStringLiteral("lastText"), QString()},
                                 {QStringLiteral("lastRaw"), QString()},
                                 {QStringLiteral("error"), QString()},
                                 {QStringLiteral("outputWarning"), QString()},
                                 {QStringLiteral("lastTakeStatus"), QString()},
                                 {QStringLiteral("lastTakeRetryable"), false},
                                 {QStringLiteral("lastTakeId"), QString()},
                                 {QStringLiteral("retrying"), false},
                                 {QStringLiteral("pendingEmail"), QString()},
                                 {QStringLiteral("otpSent"), false},
                                 {QStringLiteral("busy"), false},
                                 {QStringLiteral("oauthPending"), false},
                                 {QStringLiteral("settings"), QJsonObject{{QStringLiteral("appearance"), QStringLiteral("system")}}}};
        profile.on(QStringLiteral("status"), true, result);
        const Ran ran = invoke({"--status"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(ran.out, QByteArray("{\n"
                                     "    \"busy\": false,\n"
                                     "    \"email\": \"\",\n"
                                     "    \"error\": \"\",\n"
                                     "    \"lastRaw\": \"\",\n"
                                     "    \"lastTakeId\": \"\",\n"
                                     "    \"lastTakeRetryable\": false,\n"
                                     "    \"lastTakeStatus\": \"\",\n"
                                     "    \"lastText\": \"\",\n"
                                     "    \"name\": \"\",\n"
                                     "    \"oauthPending\": false,\n"
                                     "    \"otpSent\": false,\n"
                                     "    \"outputWarning\": \"\",\n"
                                     "    \"partial\": \"\",\n"
                                     "    \"pendingEmail\": \"\",\n"
                                     "    \"phase\": \"idle\",\n"
                                     "    \"retrying\": false,\n"
                                     "    \"settings\": {\n"
                                     "        \"appearance\": \"system\"\n"
                                     "    },\n"
                                     "    \"signedIn\": false\n"
                                     "}\n"));
        QCOMPARE(profile.requests.size(), 1);
        QCOMPARE(commandOf(profile.requests.first()), QStringLiteral("status"));
    }

    void helpBeatsACommand() {
        Profile profile;
        QVERIFY(profile.listen());
        profile.on(QStringLiteral("start"));
        const Ran ran = invoke({"--dictation", "start", "--help"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, usage());
        QCOMPARE(profile.requests.size(), 0);
    }

    void previews() {
        Profile profile;
        QStringList seen;
        int selections = 0;
        kivi::app::Hooks hooks;
        const QJsonObject selected{{QStringLiteral("app"), QStringLiteral("firefox")},
                                   {QStringLiteral("selected"), QStringLiteral("selected words\n")}};
        hooks.selectionPreview = [&] {
            ++selections;
            return selected;
        };
        hooks.contextPreview = [&](const QStringList &args) {
            seen = args;
            return QJsonObject{{QStringLiteral("screen_nodes"), QJsonArray()}};
        };
        const Ran selection = invoke({"--selection-preview"}, hooks);
        QCOMPARE(selection.code, 0);
        QCOMPARE(selection.err, QByteArray());
        QCOMPARE(selection.out, QByteArray("{\n"
                                           "    \"app\": \"firefox\",\n"
                                           "    \"selected\": \"selected words\\n\"\n"
                                           "}\n"));
        QCOMPARE(selections, 1);

        const QStringList withTarget{"--context-preview", "firefox", "Chat", "4242"};
        const Ran context = invoke(withTarget, hooks);
        QCOMPARE(context.code, 0);
        QCOMPARE(context.err, QByteArray());
        QCOMPARE(context.out, indented(QJsonObject{{QStringLiteral("screen_nodes"), QJsonArray()}}));
        QCOMPARE(seen, withTarget);

        const Ran bare = invoke({"--context-preview"}, hooks);
        QCOMPARE(bare.code, 0);
        QCOMPARE(seen, QStringList{"--context-preview"});
        QCOMPARE(profile.requests.size(), 0);

        const Ran both = invoke({"--selection-preview", "--context-preview"}, hooks);
        QCOMPARE(both.out, selection.out);
        QCOMPARE(selections, 2);
    }

    void clipboardCapture() {
        Profile profile;
        QVERIFY(profile.listen());
        profile.on(QStringLiteral("clipboard_record"));
        const auto capture = [&](const QByteArray &input, const char *state = nullptr) {
            std::optional<ScopedEnv> clipboard;
            if (state)
                clipboard.emplace("CLIPBOARD_STATE", state);
            profile.requests.clear();
            return invoke({"--clipboard-capture"}, {}, &input);
        };

        expectSilent(capture("a password", "sensitive"), 0);
        expectSilent(capture("a password", "clear"), 0);
        expectSilent(capture("a password", "nil"), 0);
        QCOMPARE(profile.requests.size(), 0);
        expectSilent(capture("   \n"), 0);
        expectSilent(capture(QByteArray(200001, 'a')), 0);
        QCOMPARE(profile.requests.size(), 0);

        const Ran kept = capture("copied elsewhere");
        expectSilent(kept, 0);
        QCOMPARE(profile.requests.size(), 1);
        const QJsonObject request = profile.requests.first();
        QCOMPARE(commandOf(request), QStringLiteral("clipboard_record"));
        QCOMPARE(request.value(QStringLiteral("text")).toString(), QStringLiteral("copied elsewhere"));
        QCOMPARE(request.value(QStringLiteral("source")).toString(), QStringLiteral("general"));
        QCOMPARE(request.value(QStringLiteral("id")).toInt(), 1);

        profile.requests.clear();
        const QByteArray full(200000, 'b');
        expectSilent(capture(full), 0);
        QCOMPARE(profile.requests.size(), 1);
        QCOMPARE(profile.requests.first().value(QStringLiteral("text")).toString(), QString::fromUtf8(full));

        const QByteArray text = "kept";
        profile.requests.clear();
        const Ran first = invoke({"--clipboard-capture", "--pill"}, {}, &text);
        expectSilent(first, 0);
        QCOMPARE(commandOf(profile.requests.first()), QStringLiteral("clipboard_record"));
        QCOMPARE(profile.requests.first().value(QStringLiteral("text")).toString(), QStringLiteral("kept"));
    }

    void daemonWhenTheSocketIsTaken() {
        Profile profile;
        int calls = 0;
        kivi::app::Hooks hooks;
        hooks.daemon = [&] {
            ++calls;
            return false;
        };
        const Ran ran = invoke({"--daemon"}, hooks);
        expectSilent(ran, 0);
        QCOMPARE(calls, 1);
        QCOMPARE(profile.requests.size(), 0);
    }

    void replyTimeouts() {
        Profile profile;
        QVERIFY(profile.listen());
        const auto delay = [&](const char *command, int ms, bool ok = true) {
            profile.server.on(QString::fromLatin1(command), kivi::ipc::Access::Control,
                              [&profile, ms, ok](const QJsonObject &request, Reply reply) {
                                  profile.requests.append(request);
                                  QTimer::singleShot(ms, &profile.server, [reply, ok] {
                                      reply(ok, {}, ok ? Message{} : Message::text(QStringLiteral("too late")));
                                  });
                              });
        };

        delay("start", 2600);
        QElapsedTimer timer;
        timer.start();
        const Ran start = invoke({"--dictation", "start"});
        const qint64 startWait = timer.elapsed();
        QCOMPARE(start.code, 1);
        QCOMPARE(start.err, QByteArray("Kivi did not answer.\n"));
        QCOMPARE(start.out, QByteArray());
        QVERIFY(startWait >= 2400);
        QVERIFY(startWait < 3200);

        delay("edit_start", 2600);
        timer.restart();
        const Ran edit = invoke({"--edit", "start"});
        const qint64 editWait = timer.elapsed();
        expectSilent(edit, 0);
        QVERIFY(editWait >= 2500);
        QVERIFY(editWait < 4000);

        delay("stop", 2000, false);
        timer.restart();
        const Ran stop = invoke({"--dictation", "stop"});
        const qint64 stopWait = timer.elapsed();
        expectSilent(stop, 0);
        QVERIFY(stopWait >= 400);
        QVERIFY(stopWait < 1000);

        delay("clipboard_record", 2200);
        timer.restart();
        const QByteArray text = "copied elsewhere";
        const Ran copy = invoke({"--clipboard-capture"}, {}, &text);
        const qint64 copyWait = timer.elapsed();
        expectSilent(copy, 0);
        QVERIFY(copyWait >= 1400);
        QVERIFY(copyWait < 2000);
    }

    void quitSignalEndsTheProcess() {
        auto *app = QCoreApplication::instance();
        kivi::app::installQuitSignalHandlers(*app);
        QTimer::singleShot(0, [] { ::raise(SIGTERM); });
        QTimer::singleShot(2000, app, &QCoreApplication::quit);
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(app->exec(), 0);
        QVERIFY(timer.elapsed() < 1000);
        struct sigaction action {};
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        ::sigaction(SIGTERM, &action, nullptr);
        ::sigaction(SIGINT, &action, nullptr);
    }
};

QTEST_GUILESS_MAIN(AppCliTests)
#include "app_cli_tests.moc"
