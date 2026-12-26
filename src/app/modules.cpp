#include "app/modules.h"

#include "account/account.h"
#include "core/paths.h"
#include "desktop/desktop.h"
#include "ipc/peer.h"
#include "take/controller.h"
#include "take/dictation_session.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QLockFile>

using namespace Qt::StringLiterals;

namespace kivi::app {
namespace {

service::Config serviceConfig() {
    service::Config config;
    config.makeDesktop = [] { return desktop::Desktop::detect(); };
    config.makeAccount = [](const service::AccountParts &parts) {
        return std::make_unique<account::Account>(parts.endpoints, parts.timings, parts.history, parts.recordings,
                                                  parts.clipboard, parts.textRing,
                                                  parts.notices);
    };
    config.makeTake = [](const service::TakeParts &parts) {
        return std::make_unique<take::Controller>(take::Services{
            parts.settings, parts.history, parts.recordings, parts.clipboard, parts.account, parts.desktop,
            parts.notices, parts.timings, take::dictationSessions(parts.endpoints, parts.timings), parts.playCue,
            parts.setDictating});
    };
    return config;
}

// A pill left by the service before this one still holds the pill's lock.
void endOldPill() {
    const QLockFile lock(KiviPaths::runtimeDir() + u"/pill.lock"_s);
    qint64 pid = 0;
    QString host;
    QString program;
    if (lock.getLockInfo(&pid, &host, &program))
        ipc::terminateKivi(pid, "--pill");
}

QJsonObject object(const QByteArray &json) { return QJsonDocument::fromJson(json).object(); }

} // namespace

Hooks commandHooks(QCoreApplication &app, std::unique_ptr<service::Service> &service) {
    Hooks hooks;
    hooks.selectionPreview = [] { return object(desktop::selectionPreview()); };
    hooks.contextPreview = [](const QStringList &args) { return object(desktop::contextPreview(args)); };
    hooks.daemon = [&app, &service] {
        service = std::make_unique<service::Service>(serviceConfig());
        QObject::connect(service.get(), &service::Service::shutdownRequested, &app, &QCoreApplication::quit);
        if (!service->listen())
            return false;
        endOldPill();
        return true;
    };
    return hooks;
}

} // namespace kivi::app
