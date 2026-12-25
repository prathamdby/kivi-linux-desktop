#pragma once

#include "core/types.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

class QLocalSocket;

// One JSON object per line over the service's socket.
namespace kivi::ipc {

inline constexpr int kProtocol = 2;

// The error of a reply or a `state` event as the window shows it.
QString shownError(const QJsonObject &payload);

// What a window that is older than the service is told.
Message updatedMessage();

// Adds `error`, and with `translatable` what the window needs to translate it.
void insertError(QJsonObject &object, const Message &error, bool translatable);

// Takes the complete lines out of `buffer`; anything that is not an object is skipped.
QList<QJsonObject> takeLines(QByteArray &buffer);

void writeLine(QLocalSocket &socket, const QJsonObject &object);

} // namespace kivi::ipc
