#include "desktop/window/sway_ipc.h"

#include <QElapsedTimer>
#include <QLocalSocket>

#include <cstring>

namespace kivi::desktop::sway {

namespace {
constexpr char kMagic[] = "i3-ipc";
constexpr qsizetype kHeader = 6 + 4 + 4;
} // namespace

QByteArray frame(uint32_t type, const QByteArray &payload) {
    QByteArray out(kMagic, 6);
    const uint32_t length = uint32_t(payload.size());
    out.append(reinterpret_cast<const char *>(&length), 4);
    out.append(reinterpret_cast<const char *>(&type), 4);
    return out + payload;
}

std::optional<std::pair<uint32_t, QByteArray>> take(QByteArray &buffer) {
    if (buffer.size() < kHeader || !buffer.startsWith(kMagic))
        return std::nullopt;
    uint32_t length = 0, type = 0;
    std::memcpy(&length, buffer.constData() + 6, 4);
    std::memcpy(&type, buffer.constData() + 10, 4);
    if (buffer.size() < kHeader + qsizetype(length))
        return std::nullopt;
    const QByteArray payload = buffer.mid(kHeader, length);
    buffer.remove(0, kHeader + length);
    return std::make_pair(type, payload);
}

std::optional<QJsonDocument> query(const QString &socket, uint32_t type, int timeoutMs) {
    QElapsedTimer clock;
    clock.start();
    QLocalSocket connection;
    connection.connectToServer(socket);
    if (!connection.waitForConnected(timeoutMs))
        return std::nullopt;
    connection.write(frame(type));
    QByteArray buffer;
    while (clock.elapsed() < timeoutMs) {
        if (auto message = take(buffer))
            return QJsonDocument::fromJson(message->second);
        if (!connection.waitForReadyRead(int(timeoutMs - clock.elapsed())))
            break;
        buffer += connection.readAll();
    }
    return std::nullopt;
}

} // namespace kivi::desktop::sway
