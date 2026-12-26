#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace kivi::desktop {

// Serves this thread's events (clipboard requests, D-Bus signals, sockets)
// until `done` answers true or the time is up. Returns the last answer.
bool waitUntil(const std::function<bool()> &done, int timeoutMs);

// Keeps serving events for the whole time.
void serveFor(int ms);

// Handles what is already waiting, without blocking.
void serveNow();

// Runs a helper to its end. Nothing when it could not start, failed or took too long.
std::optional<QByteArray> run(const QString &program, const QStringList &arguments, int timeoutMs,
                              const QByteArray &input = {});

} // namespace kivi::desktop
