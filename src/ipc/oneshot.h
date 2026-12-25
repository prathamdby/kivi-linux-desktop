#pragma once

#include "core/timings.h"

#include <QJsonObject>
#include <QString>

// Blocking calls for the `kivi` command line, which uses control commands only.
namespace kivi::ipc {

// Starts the service detached without waiting for it to answer.
bool startService();

// Connects to the service, starting it when it is not running.
bool ensureService(QString *error = nullptr);

// Sends one command and waits for its reply.
QJsonObject requestSync(const QString &command, const QJsonObject &arguments = {}, bool *ok = nullptr,
                        int timeoutMs = Kivi::kTimings.ipc.reply);

} // namespace kivi::ipc
