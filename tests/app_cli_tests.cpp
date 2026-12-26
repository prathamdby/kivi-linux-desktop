// The command line: requests, stdout, stderr and exit code for every option.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QTemporaryFile>
#include <QTimer>
#include <QtTest>

#include <csignal>
#include <unistd.h>

#include "app/cli.h"
#include "core/timings.h"
#include "ipc/protocol.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

QByteArray usage() {
    return "Usage: kivi [--version] [--help] [--status]\n"
           "       kivi --dictation <start|stop|toggle|cancel>\n"
           "       kivi --edit [start|stop|toggle|cancel]\n"
           "       kivi --paste-last\n"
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

// Records every JSON line, so an empty list can fail. Unknown commands are recorded too.
class LineLog : public QObject {
public:
    struct Answer {
        bool ok = true;
        QJsonObject result;
        QString error;
        int delayMs = 0;
    };

    bool listen(const QString &path) {
        QLocalServer::removeServer(path);
        if (!m_server.listen(path))
            return false;
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        connect(&m_server, &QLocalServer::newConnection, this, [this] { accept(); });
        return true;
    }

    void answer(const QString &command, bool ok = true, const QJsonObject &result = {}, const QString &error = {},
                int delayMs = 0) {
        m_answers.insert(command, Answer{ok, result, error, delayMs});
    }

    QList<QJsonObject> requests;

private:
    void accept() {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] { read(socket); });
            connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
        }
    }

    void read(QLocalSocket *socket) {
        QByteArray &buffer = m_buffers[socket];
        buffer.append(socket->readAll());
        for (const QJsonObject &request : kivi::ipc::takeLines(buffer))
            replyTo(socket, request);
    }

    void replyTo(QLocalSocket *socket, const QJsonObject &request) {
        requests.append(request);
        const Answer answer = m_answers.value(request.value(u"command"_s).toString());
        const auto send = [socket = QPointer<QLocalSocket>(socket), request, answer] {
            if (!socket)
                return;
            QJsonObject line{{u"id"_s, request.value(u"id"_s)}, {u"ok"_s, answer.ok}};
            if (answer.ok)
                line.insert(u"result"_s, answer.result);
            else if (!answer.error.isEmpty())
                line.insert(u"error"_s, answer.error);
            kivi::ipc::writeLine(*socket, line);
        };
        if (answer.delayMs > 0)
            QTimer::singleShot(answer.delayMs, this, send);
        else
            send();
    }

    QLocalServer m_server;
    QHash<QLocalSocket *, QByteArray> m_buffers;
    QHash<QString, Answer> m_answers;
};

struct Profile {
    QTemporaryDir dir;
    ScopedEnv runtime;
    ScopedEnv socket;
    LineLog log;

    Profile()
        : runtime("XDG_RUNTIME_DIR", (dir.path() + "/xdg").toUtf8()),
          socket("KIVI_SOCKET_PATH", (dir.path() + "/control.sock").toUtf8()) {
        QDir().mkpath(dir.path() + "/xdg");
        QFile::setPermissions(dir.path() + "/xdg", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    bool listen() { return log.listen(dir.path() + "/control.sock"); }
};

void expectSilent(const Ran &ran, std::optional<int> code) {
    QCOMPARE(ran.code, code);
    QCOMPARE(ran.out, QByteArray());
    QCOMPARE(ran.err, QByteArray());
}

QString commandOf(const QJsonObject &request) { return request.value(u"command"_s).toString(); }

void expectCommand(Profile &profile, const QStringList &args, const QString &command) {
    profile.log.requests.clear();
    const Ran ran = invoke(args);
    expectSilent(ran, 0);
    QCOMPARE(profile.log.requests.size(), 1);
    QCOMPARE(commandOf(profile.log.requests.first()), command);
    QCOMPARE(profile.log.requests.first().value(u"id"_s).toInt(), 1);
    QCOMPARE(profile.log.requests.first().keys(), QStringList({u"command"_s, u"id"_s}));
}

} // namespace

class AppCliTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setApplicationName(u"kivi"_s);
        QCoreApplication::setApplicationVersion(QStringLiteral(KIVI_TEST_VERSION));
    }

    void versionPrintsTheVersion() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--version"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void helpPrintsUsage() {
        Profile profile;
        QVERIFY(profile.listen());
        for (const QString &flag : {u"--help"_s, u"-h"_s}) {
            profile.log.requests.clear();
            const Ran ran = invoke({flag});
            QCOMPARE(ran.code, 0);
            QCOMPARE(ran.out, usage());
            QCOMPARE(ran.err, QByteArray());
            QCOMPARE(profile.log.requests.size(), 0);
        }
    }

    void versionBeatsHelp() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--help", "--version"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("kivi " KIVI_TEST_VERSION "\n"));
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void pasteLastIsACommandLine() {
        QVERIFY(kivi::app::isCommandLine({u"--paste-last"_s}));
    }

    void pasteLastSendsThatCommand() {
        Profile profile;
        QVERIFY(profile.listen());
        expectCommand(profile, {u"--paste-last"_s}, u"paste_last"_s);
    }

    void windowAndPillArgumentsAreNotTheCommandLine() {
        for (const QStringList &args : {QStringList{}, QStringList{"--nope"}, QStringList{"--pill"},
                                        QStringList{"--pill", "--version"}, QStringList{"--pill", "--status"}})
            QVERIFY(!kivi::app::isCommandLine(args));
    }

    void dictationVerbSendsThatCommand() {
        Profile profile;
        QVERIFY(profile.listen());
        const QList<QPair<QString, QString>> verbs = {
            {u"start"_s, u"start"_s},
            {u"stop"_s, u"stop"_s},
            {u"toggle"_s, u"toggle"_s},
            {u"cancel"_s, u"cancel"_s},
        };
        for (const auto &verb : verbs)
            expectCommand(profile, {"--dictation", verb.first}, verb.second);
    }

    void editVerbSendsThatCommand() {
        Profile profile;
        QVERIFY(profile.listen());
        const QList<QPair<QString, QString>> verbs = {
            {u"start"_s, u"edit_start"_s},
            {u"stop"_s, u"edit_stop"_s},
            {u"toggle"_s, u"edit_toggle"_s},
            {u"cancel"_s, u"edit_cancel"_s},
        };
        for (const auto &verb : verbs)
            expectCommand(profile, {"--edit", verb.first}, verb.second);
    }

    void editWithoutAVerbSendsToggle() {
        Profile profile;
        QVERIFY(profile.listen());
        expectCommand(profile, {"--edit"}, u"edit_toggle"_s);
    }

    void dictationWithoutAVerbPrintsUsage() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--dictation"});
        QCOMPARE(ran.code, 2);
        QCOMPARE(ran.err, QByteArray("Usage: kivi --dictation <start|stop|toggle|cancel>\n"));
        QCOMPARE(ran.out, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void dictationBogusVerbPrintsUsage() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--dictation", "bogus"});
        QCOMPARE(ran.code, 2);
        QCOMPARE(ran.err, QByteArray("Usage: kivi --dictation <start|stop|toggle|cancel>\n"));
        QCOMPARE(ran.out, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void editBogusVerbPrintsUsage() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--edit", "bogus"});
        QCOMPARE(ran.code, 2);
        QCOMPARE(ran.err, QByteArray("Usage: kivi --edit [start|stop|toggle|cancel]\n"));
        QCOMPARE(ran.out, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void refusedStartPrintsTheReason() {
        Profile profile;
        QVERIFY(profile.listen());
        const QString reason = u"Sign in with your Sarvam account first."_s;
        for (const QString &command : {u"start"_s, u"toggle"_s, u"edit_start"_s, u"edit_toggle"_s})
            profile.log.answer(command, false, {}, reason);
        for (const QStringList &args : {QStringList{"--dictation", "start"}, QStringList{"--dictation", "toggle"},
                                        QStringList{"--edit", "start"}, QStringList{"--edit", "toggle"},
                                        QStringList{"--edit"}}) {
            profile.log.requests.clear();
            const Ran ran = invoke(args);
            QCOMPARE(ran.code, 1);
            QCOMPARE(ran.out, QByteArray());
            QCOMPARE(ran.err, QByteArray("Sign in with your Sarvam account first.\n"));
            QCOMPARE(profile.log.requests.size(), 1);
        }
    }

    void missingErrorPrintsRequestFailed() {
        Profile profile;
        QVERIFY(profile.listen());
        profile.log.answer(u"start"_s, false);
        const Ran ran = invoke({"--dictation", "start"});
        QCOMPARE(ran.code, 1);
        QCOMPARE(ran.err, QByteArray("Request failed.\n"));
        QCOMPARE(ran.out, QByteArray());
        QCOMPARE(profile.log.requests.size(), 1);
    }

    // stop and cancel use requestSync, so a missing service is still success.
    // The runtime dir stays set so QStandardPaths does not warn into the captured stdout.
    void stopAndCancelNeedNoService() {
        Profile profile;
        QVERIFY(profile.dir.isValid());
        for (const QStringList &args : {QStringList{"--dictation", "stop"}, QStringList{"--dictation", "cancel"},
                                        QStringList{"--edit", "stop"}, QStringList{"--edit", "cancel"}}) {
            QElapsedTimer timer;
            timer.start();
            const Ran ran = invoke(args);
            expectSilent(ran, 0);
            QVERIFY2(timer.elapsed() < 2000, qPrintable(args.join(' ')));
        }
    }

    void statusPrintsTheResult() {
        Profile profile;
        QVERIFY(profile.listen());
        const QJsonObject result{{u"signedIn"_s, false},
                                 {u"email"_s, QString()},
                                 {u"name"_s, QString()},
                                 {u"phase"_s, u"idle"_s},
                                 {u"partial"_s, QString()},
                                 {u"lastText"_s, QString()},
                                 {u"lastRaw"_s, QString()},
                                 {u"error"_s, QString()},
                                 {u"outputWarning"_s, QString()},
                                 {u"lastTakeStatus"_s, QString()},
                                 {u"lastTakeRetryable"_s, false},
                                 {u"lastTakeId"_s, QString()},
                                 {u"retrying"_s, false},
                                 {u"pendingEmail"_s, QString()},
                                 {u"otpSent"_s, false},
                                 {u"busy"_s, false},
                                 {u"oauthPending"_s, false},
                                 {u"settings"_s, QJsonObject{{u"appearance"_s, u"system"_s}}}};
        profile.log.answer(u"status"_s, true, result);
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
        QCOMPARE(profile.log.requests.size(), 1);
        QCOMPARE(commandOf(profile.log.requests.first()), u"status"_s);
    }

    void helpBeatsACommand() {
        Profile profile;
        QVERIFY(profile.listen());
        const Ran ran = invoke({"--dictation", "start", "--help"});
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, usage());
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void selectionPreviewPrintsTheHook() {
        Profile profile;
        QVERIFY(profile.listen());
        int selections = 0;
        kivi::app::Hooks hooks;
        const QJsonObject selected{{u"app"_s, u"firefox"_s}, {u"selected"_s, u"selected words\n"_s}};
        hooks.selectionPreview = [&] {
            ++selections;
            return selected;
        };
        const Ran ran = invoke({"--selection-preview"}, hooks);
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(ran.out, QByteArray("{\n"
                                     "    \"app\": \"firefox\",\n"
                                     "    \"selected\": \"selected words\\n\"\n"
                                     "}\n"));
        QCOMPARE(selections, 1);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void contextPreviewPassesTheTarget() {
        Profile profile;
        QVERIFY(profile.listen());
        QStringList seen;
        kivi::app::Hooks hooks;
        hooks.contextPreview = [&](const QStringList &args) {
            seen = args;
            return QJsonObject{{u"screen_nodes"_s, QJsonArray()}};
        };
        const QStringList withTarget{"--context-preview", "firefox", "Chat", "4242"};
        const Ran ran = invoke(withTarget, hooks);
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.err, QByteArray());
        QCOMPARE(ran.out, indented(QJsonObject{{u"screen_nodes"_s, QJsonArray()}}));
        QCOMPARE(seen, withTarget);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void contextPreviewWithoutATargetPassesTheFlag() {
        Profile profile;
        QVERIFY(profile.listen());
        QStringList seen;
        kivi::app::Hooks hooks;
        hooks.contextPreview = [&](const QStringList &args) {
            seen = args;
            return QJsonObject{};
        };
        const Ran ran = invoke({"--context-preview"}, hooks);
        QCOMPARE(ran.code, 0);
        QCOMPARE(seen, QStringList{"--context-preview"});
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void selectionPreviewBeatsContextPreview() {
        Profile profile;
        QVERIFY(profile.listen());
        int selections = 0;
        bool contextCalled = false;
        kivi::app::Hooks hooks;
        const QJsonObject selected{{u"app"_s, u"firefox"_s}, {u"selected"_s, u"selected words\n"_s}};
        hooks.selectionPreview = [&] {
            ++selections;
            return selected;
        };
        hooks.contextPreview = [&](const QStringList &) {
            contextCalled = true;
            return QJsonObject{{u"screen_nodes"_s, QJsonArray()}};
        };
        const Ran ran = invoke({"--selection-preview", "--context-preview"}, hooks);
        QCOMPARE(ran.code, 0);
        QCOMPARE(ran.out, QByteArray("{\n"
                                     "    \"app\": \"firefox\",\n"
                                     "    \"selected\": \"selected words\\n\"\n"
                                     "}\n"));
        QCOMPARE(selections, 1);
        QVERIFY(!contextCalled);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void clipboardCaptureSkipsSensitiveState() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray input = "a password";
        for (const char *state : {"sensitive", "clear", "nil"}) {
            ScopedEnv clipboard("CLIPBOARD_STATE", state);
            const Ran ran = invoke({"--clipboard-capture"}, {}, &input);
            expectSilent(ran, 0);
        }
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void clipboardCaptureSkipsBlankText() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray input = "   \n";
        expectSilent(invoke({"--clipboard-capture"}, {}, &input), 0);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void clipboardCaptureSkipsOversizedText() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray input(200001, 'a');
        expectSilent(invoke({"--clipboard-capture"}, {}, &input), 0);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void clipboardCaptureSendsTheText() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray input = "copied elsewhere";
        expectSilent(invoke({"--clipboard-capture"}, {}, &input), 0);
        QCOMPARE(profile.log.requests.size(), 1);
        const QJsonObject request = profile.log.requests.first();
        QCOMPARE(commandOf(request), u"clipboard_record"_s);
        QCOMPARE(request.value(u"text"_s).toString(), u"copied elsewhere"_s);
        QCOMPARE(request.value(u"source"_s).toString(), u"general"_s);
        QCOMPARE(request.value(u"id"_s).toInt(), 1);
    }

    void clipboardCaptureKeepsTwoHundredThousandBytes() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray full(200000, 'b');
        expectSilent(invoke({"--clipboard-capture"}, {}, &full), 0);
        QCOMPARE(profile.log.requests.size(), 1);
        QCOMPARE(profile.log.requests.first().value(u"text"_s).toString(), QString::fromUtf8(full));
    }

    void clipboardCaptureWithPillStillSends() {
        Profile profile;
        QVERIFY(profile.listen());
        const QByteArray text = "kept";
        expectSilent(invoke({"--clipboard-capture", "--pill"}, {}, &text), 0);
        QCOMPARE(profile.log.requests.size(), 1);
        QCOMPARE(commandOf(profile.log.requests.first()), u"clipboard_record"_s);
        QCOMPARE(profile.log.requests.first().value(u"text"_s).toString(), u"kept"_s);
    }

    void daemonWhenTheSocketIsTaken() {
        Profile profile;
        QVERIFY(profile.listen());
        int calls = 0;
        kivi::app::Hooks hooks;
        hooks.daemon = [&] {
            ++calls;
            return false;
        };
        const Ran ran = invoke({"--daemon"}, hooks);
        expectSilent(ran, 0);
        QCOMPARE(calls, 1);
        QCOMPARE(profile.log.requests.size(), 0);
    }

    void dictationStartTimesOut() {
        Profile profile;
        QVERIFY(profile.listen());
        const int timeout = Kivi::kTimings.app.dictationReply;
        profile.log.answer(u"start"_s, true, {}, {}, timeout + 100);
        QElapsedTimer timer;
        timer.start();
        const Ran ran = invoke({"--dictation", "start"});
        const qint64 waited = timer.elapsed();
        QCOMPARE(ran.code, 1);
        QCOMPARE(ran.err, QByteArray("Kivi did not answer.\n"));
        QCOMPARE(ran.out, QByteArray());
        QVERIFY(waited >= timeout - 100);
        QVERIFY(waited < timeout + 700);
    }

    void editStartWaitsForTheReply() {
        Profile profile;
        QVERIFY(profile.listen());
        constexpr int kDelayMs = 2600;
        profile.log.answer(u"edit_start"_s, true, {}, {}, kDelayMs);
        QElapsedTimer timer;
        timer.start();
        const Ran ran = invoke({"--edit", "start"});
        const qint64 waited = timer.elapsed();
        expectSilent(ran, 0);
        QVERIFY(waited >= kDelayMs - 100);
        QVERIFY(waited < Kivi::kTimings.app.editReply - 2000);
    }

    void silentStopReturnsBeforeTheReply() {
        Profile profile;
        QVERIFY(profile.listen());
        const int timeout = Kivi::kTimings.app.silentStop;
        profile.log.answer(u"stop"_s, false, {}, u"too late"_s, 2000);
        QElapsedTimer timer;
        timer.start();
        const Ran ran = invoke({"--dictation", "stop"});
        const qint64 waited = timer.elapsed();
        expectSilent(ran, 0);
        QVERIFY(waited >= timeout - 100);
        QVERIFY(waited < timeout + 500);
    }

    void clipboardCaptureReturnsBeforeTheReply() {
        Profile profile;
        QVERIFY(profile.listen());
        const int timeout = Kivi::kTimings.app.clipboardCapture;
        profile.log.answer(u"clipboard_record"_s, true, {}, {}, 2200);
        QElapsedTimer timer;
        timer.start();
        const QByteArray text = "copied elsewhere";
        const Ran ran = invoke({"--clipboard-capture"}, {}, &text);
        const qint64 waited = timer.elapsed();
        expectSilent(ran, 0);
        QVERIFY(waited >= timeout - 100);
        QVERIFY(waited < timeout + 500);
    }

    void quitSignalEndsTheProcess() {
        auto *app = QCoreApplication::instance();
        kivi::app::installQuitSignalHandlers(*app);
        QTimer::singleShot(0, app, [] { ::raise(SIGTERM); });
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
