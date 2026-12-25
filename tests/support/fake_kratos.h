#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <functional>
#include <memory>

namespace support {

// An Ory Kratos on 127.0.0.1 that answers by "METHOD path", query left out.
class FakeKratos : public QObject {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QByteArray query;
        QMap<QByteArray, QByteArray> headers;
        QByteArray raw;
        QJsonObject body;
    };
    struct Response {
        int status = 200;
        QByteArray body = "{}";
        QList<QByteArray> headers;
        bool hang = false;
    };
    using Route = std::function<Response(const Request &)>;

    FakeKratos() {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection())
                read(socket);
        });
    }

    QUrl base() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/identity/").arg(m_server.serverPort())); }
    QString url(const QString &path) const { return base().toString() + path; }

    void on(const QByteArray &method, const QByteArray &path, Route route) {
        m_routes.insert(method + " /identity/" + path, std::move(route));
    }
    void on(const QByteArray &method, const QByteArray &path, int status, const QJsonObject &body,
            const QList<QByteArray> &headers = {}) {
        const Response response{status, QJsonDocument(body).toJson(QJsonDocument::Compact), headers, false};
        on(method, path, [response](const Request &) { return response; });
    }

    int count(const QByteArray &method, const QByteArray &path) const {
        int found = 0;
        for (const Request &request : requests)
            found += request.method == method && request.path == "/identity/" + path;
        return found;
    }

    QList<Request> requests;

private:
    void read(QTcpSocket *socket) {
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            const int headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
            const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
            if (requestLine.size() < 2)
                return;
            Request request;
            for (const QByteArray &line : lines.mid(1)) {
                const int colon = line.indexOf(':');
                if (colon > 0)
                    request.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
            }
            const int length = request.headers.value("content-length").toInt();
            if (buffer->size() < headerEnd + 4 + length)
                return;
            const int mark = requestLine.at(1).indexOf('?');
            request.method = requestLine.at(0);
            request.path = mark < 0 ? requestLine.at(1) : requestLine.at(1).left(mark);
            request.query = mark < 0 ? QByteArray() : requestLine.at(1).mid(mark + 1);
            request.raw = buffer->mid(headerEnd + 4, length);
            request.body = QJsonDocument::fromJson(request.raw).object();
            buffer->remove(0, headerEnd + 4 + length);
            requests.append(request);
            const Route route = m_routes.value(request.method + ' ' + request.path);
            const Response response = route ? route(request) : Response{404, "{}", {}, false};
            if (response.hang)
                return;
            QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status) + " Status\r\nContent-Length: "
                             + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n";
            bool typed = false;
            for (const QByteArray &header : response.headers) {
                raw += header + "\r\n";
                typed = typed || header.toLower().startsWith("content-type:");
            }
            if (!typed)
                raw += "Content-Type: application/json\r\n";
            socket->write(raw + "\r\n" + response.body);
            socket->disconnectFromHost();
        });
    }

    QTcpServer m_server;
    QHash<QByteArray, Route> m_routes;
};

inline QJsonObject kratosFlow(const QString &action, const QString &csrf = {}) {
    QJsonObject ui{{"action", action}};
    if (!csrf.isEmpty())
        ui.insert("nodes", QJsonArray{QJsonObject{{"attributes", QJsonObject{{"name", "csrf_token"},
                                                                             {"type", "hidden"},
                                                                             {"value", csrf}}}}});
    return {{"id", "flow-1"}, {"expires_at", "2099-01-01T00:00:00.123456Z"}, {"ui", ui}};
}

inline QJsonObject kratosMessage(const QString &text, int id = 0) {
    QJsonObject message{{"type", "error"}, {"text", text}};
    if (id)
        message.insert("id", id);
    return {{"ui", QJsonObject{{"messages", QJsonArray{message}}}}};
}

} // namespace support
