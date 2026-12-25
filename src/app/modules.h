#pragma once

#include "app/cli.h"
#include "service/service.h"

#include <memory>

// Where the modules meet: which implementation stands behind each port.
namespace kivi::app {

// The command line's hooks. The service `--daemon` starts is kept in `service`,
// which has to be destroyed before `app`.
Hooks commandHooks(QCoreApplication &app, std::unique_ptr<kivi::service::Service> &service);

} // namespace kivi::app
