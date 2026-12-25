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
    return fail(response.value(QStringLiteral("error")).toString(QStringLiteral("Request failed.")));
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

    kivi::ipc::requestSync(QStringLiteral("clipboard_record"),
                           {{QStringLiteral("text"), text}, {QStringLiteral("source"), QStringLiteral("general")}},
                           nullptr, Kivi::kTimings.app.clipboardCapture);
    return 0;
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
    if (args.contains(QStringLiteral("--clipboard-capture")))
        return true;
    if (args.contains(QStringLiteral("--pill")))
        return false;
    for (const char *option : {"--daemon", "--dictation", "--edit", "--selection-preview", "--context-preview",
                               "--status", "--version", "--help", "-h"}) {
        if (args.contains(QLatin1String(option)))
            return true;
    }
    return false;
}

int runCli(QCoreApplication &app, const QStringList &args, const Hooks &hooks) {
    if (args.contains(QStringLiteral("--clipboard-capture")))
        return runClipboardCapture();
    if (args.contains(QStringLiteral("--version"))) {
        QTextStream(stdout) << "kivi " << app.applicationVersion() << '\n';
        return 0;
    }
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        printUsage();
        return 0;
    }
    if (args.contains(QStringLiteral("--daemon"))) {
        if (!hooks.daemon())
            return 0;
        installQuitSignalHandlers(app);
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--pill")});
        return app.exec();
    }
    const int dictationIndex = args.indexOf(QStringLiteral("--dictation"));
    if (dictationIndex >= 0) {
        const QString command = dictationIndex + 1 < args.size() ? args.at(dictationIndex + 1) : QString();
        if (command == QLatin1String("stop") || command == QLatin1String("cancel")) {
            // Nothing to stop is success: Omarchy may call stop without a take.
            kivi::ipc::requestSync(command, {}, nullptr, Kivi::kTimings.app.silentStop);
            return 0;
        }
        if (command == QLatin1String("start") || command == QLatin1String("toggle")) {
            QString error;
            if (!kivi::ipc::ensureService(&error))
                return fail(error);
            bool ok = false;
            const QJsonObject response =
                kivi::ipc::requestSync(command, {}, &ok, Kivi::kTimings.app.dictationReply);
            if (!ok)
                return failRequest(response);
            return 0;
        }
        QTextStream(stderr) << "Usage: kivi --dictation <start|stop|toggle|cancel>\n";
        return 2;
    }
    const int editIndex = args.indexOf(QStringLiteral("--edit"));
    if (editIndex >= 0) {
        const QString command = editIndex + 1 < args.size() ? args.at(editIndex + 1) : QStringLiteral("toggle");
        if (command == QLatin1String("stop") || command == QLatin1String("cancel")) {
            kivi::ipc::requestSync(command == QLatin1String("stop") ? QStringLiteral("edit_stop")
                                                                   : QStringLiteral("edit_cancel"),
                                   {}, nullptr, Kivi::kTimings.app.silentStop);
            return 0;
        }
        if (command == QLatin1String("start") || command == QLatin1String("toggle")) {
            QString error;
            if (!kivi::ipc::ensureService(&error))
                return fail(error);
            bool ok = false;
            const QJsonObject response = kivi::ipc::requestSync(
                command == QLatin1String("start") ? QStringLiteral("edit_start") : QStringLiteral("edit_toggle"), {},
                &ok, Kivi::kTimings.app.editReply);
            if (!ok)
                return failRequest(response);
            return 0;
        }
        QTextStream(stderr) << "Usage: kivi --edit [start|stop|toggle|cancel]\n";
        return 2;
    }
    if (args.contains(QStringLiteral("--selection-preview"))) {
        printJson(hooks.selectionPreview());
        return 0;
    }
    if (args.contains(QStringLiteral("--context-preview"))) {
        printJson(hooks.contextPreview(args));
        return 0;
    }
    if (args.contains(QStringLiteral("--status"))) {
        QString error;
        if (!kivi::ipc::ensureService(&error))
            return fail(error);
        bool ok = false;
        const QJsonObject response =
            kivi::ipc::requestSync(QStringLiteral("status"), {}, &ok, Kivi::kTimings.app.statusReply);
        if (!ok)
            return failRequest(response);
        printJson(response.value(QStringLiteral("result")).toObject());
        return 0;
    }
    printUsage();
    return 2;
}

} // namespace kivi::app
