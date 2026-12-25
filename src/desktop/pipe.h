#pragma once

#include <QByteArray>

#include <optional>

// Clipboard data travels through file descriptors.
namespace kivi::desktop {

// Writes everything to `fd` and closes it, without blocking the caller.
void writeAndClose(int fd, const QByteArray &data);

// Reads `fd` to its end and closes it. Nothing when it took longer than
// `timeoutMs` or held more than `limit` bytes. Events are served meanwhile.
std::optional<QByteArray> readAndClose(int fd, int timeoutMs, qsizetype limit);

} // namespace kivi::desktop
