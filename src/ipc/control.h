#pragma once

#include "core/timings.h"

#include <QJsonObject>
#include <QString>

// Synchronous helpers used by the `kivi` command line modes.
namespace KiviControl {

// Starts the daemon detached without waiting for it to answer.
bool startDaemon();

// Connects to the daemon, starting it detached when it is not running.
bool ensureDaemon(QString *error = nullptr);

// Sends one command and waits for its response. Events pushed before the
// response are ignored; the daemon pushes fresh state after every command.
QJsonObject requestSync(const QString &command, const QJsonObject &arguments = {}, bool *ok = nullptr,
                        int timeoutMs = Kivi::kTimings.ipc.reply);

} // namespace KiviControl
