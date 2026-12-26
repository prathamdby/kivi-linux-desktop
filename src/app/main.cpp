// Kivi: voice dictation with your Sarvam account on the Linux desktop.

#include "app/cli.h"
#include "app/modules.h"
#include "app/window.h"
#include "desktop/pill/surface.h"
#include "ui/pill_window.h"

#include <QCoreApplication>
#include <QGuiApplication>

using namespace Qt::StringLiterals;

namespace {

void setAppIdentity(QCoreApplication &app) {
    app.setApplicationName(u"kivi"_s);
    app.setApplicationVersion(QStringLiteral(KIVI_VERSION));
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList args;
    args.reserve(argc - 1);
    for (int i = 1; i < argc; ++i)
        args.append(QString::fromLocal8Bit(argv[i]));

    if (kivi::app::isCommandLine(args)) {
        QCoreApplication app(argc, argv);
        setAppIdentity(app);
        std::unique_ptr<kivi::service::Service> service;
        return kivi::app::runCli(app, args, kivi::app::commandHooks(app, service));
    }
    if (args.contains(u"--pill"_s)) {
        kivi::desktop::preparePillPlatform();
        QGuiApplication app(argc, argv);
        setAppIdentity(app);
        return kivi::ui::runPill(app);
    }
    QGuiApplication app(argc, argv);
    setAppIdentity(app);
    return kivi::app::runWindow(app);
}
