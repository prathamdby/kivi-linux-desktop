#include "desktop/pipe.h"

#include "desktop/loop.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <pthread.h>
#include <thread>
#include <unistd.h>

namespace kivi::desktop {

void writeAndClose(int fd, const QByteArray &data) {
    // The reader may take its time or leave early, so this gets its own thread,
    // where a closed pipe is an error instead of a signal.
    std::thread([fd, data] {
        sigset_t pipe;
        sigemptyset(&pipe);
        sigaddset(&pipe, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
        const int flags = fcntl(fd, F_GETFL);
        if (flags >= 0)
            fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
        qsizetype sent = 0;
        while (sent < data.size()) {
            const ssize_t wrote = ::write(fd, data.constData() + sent, size_t(data.size() - sent));
            if (wrote < 0 && errno == EINTR)
                continue;
            if (wrote <= 0)
                break;
            sent += wrote;
        }
        ::close(fd);
    }).detach();
}

std::optional<QByteArray> readAndClose(int fd, int timeoutMs, qsizetype limit) {
    fcntl(fd, F_SETFL, O_NONBLOCK);
    QByteArray data;
    bool done = false;
    bool failed = false;
    waitUntil(
        [&] {
            char buffer[65536];
            while (!done && !failed) {
                const ssize_t got = ::read(fd, buffer, sizeof buffer);
                if (got > 0) {
                    data.append(buffer, got);
                    failed = data.size() > limit;
                } else if (got == 0) {
                    done = true;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else if (errno != EINTR) {
                    failed = true;
                }
            }
            return done || failed;
        },
        timeoutMs);
    ::close(fd);
    if (!done || failed)
        return std::nullopt;
    return data;
}

} // namespace kivi::desktop
