#include "ipc/protocol.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>

using namespace Qt::StringLiterals;

namespace kivi::ipc {

QString shownError(const QJsonObject &payload) {
    const QString source = payload.value(u"errorSource"_s).toString();
    if (source.isEmpty())
        return payload.value(u"error"_s).toString();
    QString shown = QCoreApplication::translate("Kivi", source.toUtf8().constData());
    const QJsonArray args = payload.value(u"errorArgs"_s).toArray();
    for (const QJsonValue &arg : args)
        shown = shown.arg(arg.toString());
    return shown;
}

Message updatedMessage() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Kivi was updated. Close this window and open it again."), {}, {}};
}

void insertError(QJsonObject &object, const Message &error, bool translatable) {
    object.insert(u"error"_s, error.english());
    if (translatable && error.source) {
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
