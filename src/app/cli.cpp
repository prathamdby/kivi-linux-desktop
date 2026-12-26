#include "app/cli.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSocketNotifier>
#include <QTextStream>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

#include "core/timings.h"
#include "ipc/oneshot.h"

using namespace Qt::StringLiterals;

namespace kivi::app {
namespace {

int g_quitSignalPipe[2] = {-1, -1};

void quitSignalHandler(int) {
    const char byte = 1;
    if (g_quitSignalPipe[1] >= 0)
        (void)::write(g_quitSignalPipe[1], &byte, 1);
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
        << "       kivi --paste-last\n"
        << "       kivi --context-preview [app-class window-title pid]\n"
        << "       kivi --selection-preview\n"
        << "       kivi --clipboard-capture\n"
        << "       kivi --daemon\n"
        << "\n"
        << "With no arguments, kivi opens its window and connects to the background service.\n";
}

int fail(const QString &error) {
    QTextStream(stderr) << error << '\n';
    return 1;
}

int failRequest(const QJsonObject &response) {
    return fail(response.value(u"error"_s).toString(u"Request failed."_s));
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

    kivi::ipc::requestSync(u"clipboard_record"_s,
                           {{u"text"_s, text}, {u"source"_s, u"general"_s}},
                           nullptr, Kivi::kTimings.app.clipboardCapture);
    return 0;
}

// Starts the service if needed, sends the command and prints why it was refused.
int send(const QString &command, int timeoutMs, QJsonObject *result = nullptr) {
    QString error;
    if (!kivi::ipc::ensureService(&error))
        return fail(error);
    bool ok = false;
    const QJsonObject response = kivi::ipc::requestSync(command, {}, &ok, timeoutMs);
    if (!ok)
        return failRequest(response);
    if (result)
        *result = response.value(u"result"_s).toObject();
    return 0;
}

int runDictation(const QStringList &args) {
    const QString command = args.value(args.indexOf(u"--dictation"_s) + 1);
    if (command == "stop"_L1 || command == "cancel"_L1) {
        // Nothing to stop is success: a hotkey may call stop without a take.
        kivi::ipc::requestSync(command, {}, nullptr, Kivi::kTimings.app.silentStop);
        return 0;
    }
    if (command == "start"_L1 || command == "toggle"_L1)
        return send(command, Kivi::kTimings.app.dictationReply);
    QTextStream(stderr) << "Usage: kivi --dictation <start|stop|toggle|cancel>\n";
    return 2;
}

int runEdit(const QStringList &args) {
    const QString command = args.value(args.indexOf(u"--edit"_s) + 1, u"toggle"_s);
    if (command == "stop"_L1 || command == "cancel"_L1) {
        kivi::ipc::requestSync(u"edit_"_s + command, {}, nullptr, Kivi::kTimings.app.silentStop);
        return 0;
    }
    if (command == "start"_L1 || command == "toggle"_L1)
        return send(u"edit_"_s + command, Kivi::kTimings.app.editReply);
    QTextStream(stderr) << "Usage: kivi --edit [start|stop|toggle|cancel]\n";
    return 2;
}

int runStatus() {
    QJsonObject status;
    const int code = send(u"status"_s, Kivi::kTimings.app.statusReply, &status);
    if (code == 0)
        printJson(status);
    return code;
}

} // namespace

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

bool isCommandLine(const QStringList &args) {
    if (args.contains(u"--clipboard-capture"_s))
        return true;
    if (args.contains(u"--pill"_s))
        return false;
    for (const char *option : {"--daemon", "--dictation", "--edit", "--paste-last", "--selection-preview",
                               "--context-preview", "--status", "--version", "--help", "-h"}) {
        if (args.contains(QLatin1String(option)))
            return true;
    }
    return false;
}

int runCli(QCoreApplication &app, const QStringList &args, const Hooks &hooks) {
    if (args.contains(u"--clipboard-capture"_s))
        return runClipboardCapture();
    if (args.contains(u"--version"_s)) {
        QTextStream(stdout) << "kivi " << app.applicationVersion() << '\n';
        return 0;
    }
    if (args.contains(u"--help"_s) || args.contains(u"-h"_s)) {
        printUsage();
        return 0;
    }
    if (args.contains(u"--daemon"_s)) {
        if (!hooks.daemon())
            return 0;
        installQuitSignalHandlers(app);
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {u"--pill"_s});
        return app.exec();
    }
    if (args.contains(u"--dictation"_s))
        return runDictation(args);
    if (args.contains(u"--edit"_s))
        return runEdit(args);
    if (args.contains(u"--paste-last"_s))
        return send(u"paste_last"_s, Kivi::kTimings.app.dictationReply);
    if (args.contains(u"--selection-preview"_s)) {
        printJson(hooks.selectionPreview());
        return 0;
    }
    if (args.contains(u"--context-preview"_s)) {
        printJson(hooks.contextPreview(args));
        return 0;
    }
    if (args.contains(u"--status"_s))
        return runStatus();
    printUsage();
    return 2;
}

} // namespace kivi::app
