#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QString>

#include <optional>

class QLocalSocket;

// The i3 IPC framing sway speaks.
namespace kivi::desktop::sway {

inline constexpr uint32_t kGetOutputs = 3;
inline constexpr uint32_t kGetTree = 4;
inline constexpr uint32_t kSubscribe = 2;

QByteArray frame(uint32_t type, const QByteArray &payload = {});
// Takes one whole message out of `buffer`; nothing when it is not all there.
std::optional<std::pair<uint32_t, QByteArray>> take(QByteArray &buffer);
// One request on its own connection.
std::optional<QJsonDocument> query(const QString &socket, uint32_t type, int timeoutMs);

} // namespace kivi::desktop::sway
