#include "ipc/protocol.h"

#include "core/message.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>

using namespace Qt::StringLiterals;

namespace kivi::ipc {

bool serviceIsIdle(const QJsonObject &state) {
    return state.value(u"phase"_s).toString() == "idle"_L1 && !state.value(u"retrying"_s).toBool()
           && !state.value(u"busy"_s).toBool() && !state.value(u"oauthPending"_s).toBool()
           && !state.value(u"otpSent"_s).toBool();
}

namespace {

QString argText(const QJsonValue &value) {
    return value.isDouble() ? QString::number(value.toDouble()) : value.toString();
}

} // namespace

Message errorMessage(const QJsonObject &payload, const QString &errorKey) {
    const QString source = payload.value(errorKey + u"Source"_s).toString();
    if (source.isEmpty())
        return Message::text(payload.value(errorKey).toString());
    Message message;
    message.source = source.toUtf8();
    const QJsonArray args = payload.value(errorKey + u"Args"_s).toArray();
    for (const QJsonValue &value : args)
        message.args.append(argText(value));
    return message;
}

QString shownError(const QJsonObject &payload) {
    return kivi::core::shown(errorMessage(payload));
}

Message updatedMessage() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Kivi was updated. Close this window and open it again."), {}, {}};
}

void insertError(QJsonObject &object, const Message &error, bool translatable) {
    object.insert(u"error"_s, error.english());
    if (translatable && !error.source.isEmpty()) {
        object.insert(u"errorSource"_s, QString::fromUtf8(error.source));
        object.insert(u"errorArgs"_s, QJsonArray::fromStringList(error.args));
    }
}

QList<QJsonObject> takeLines(QByteArray &buffer) {
    QList<QJsonObject> objects;
    int newline = -1;
    while ((newline = buffer.indexOf('\n')) >= 0) {
        const QJsonDocument document = QJsonDocument::fromJson(buffer.left(newline).trimmed());
        buffer.remove(0, newline + 1);
        if (document.isObject())
            objects.append(document.object());
    }
    return objects;
}

void writeLine(QLocalSocket &socket, const QJsonObject &object) {
    if (socket.state() != QLocalSocket::ConnectedState)
        return;
    socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
    socket.flush();
}

} // namespace kivi::ipc
