#include "account/loopback_listener.h"

#include "account/oauth_urls.h"

#include <QHostAddress>
#include <QPointer>
#include <QTcpSocket>

#include <memory>

namespace kivi::account {

namespace {

QByteArray page(bool signedIn) {
    const QByteArray title = signedIn ? QByteArrayLiteral("signed in - kivi")
                                      : QByteArrayLiteral("one more step - kivi");
    const QByteArray heading = signedIn ? QByteArrayLiteral("You are signed in.")
                                        : QByteArrayLiteral("Head back to Kivi.");
    const QByteArray detail = signedIn ? QByteArrayLiteral("You can close this tab.")
                                       : QByteArrayLiteral("Kivi is finishing your sign-in.");
    return QByteArrayLiteral("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                             "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>")
           + title
           + QByteArrayLiteral("</title><style>:root{color-scheme:light dark}"
                               "body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;"
                               "font:16px/1.6 system-ui,sans-serif;background:#f6f3ea;color:#1a1c18}"
                               "main{max-width:26rem;padding:24px;text-align:center}"
                               "@media(prefers-color-scheme:dark){body{background:#0c0e0c;color:#edeae0}}"
                               "h1{font-size:28px;font-weight:500;margin:0 0 12px}"
                               "p{margin:0;color:#5a5f55}@media(prefers-color-scheme:dark){p{color:#9aa093}}"
                               "</style></head><body><main><h1>")
           + heading + QByteArrayLiteral("</h1><p>") + detail
           + QByteArrayLiteral("</p></main></body></html>");
}

// One request per connection: nothing read after the answer counts.
void answer(QTcpSocket *socket, const QByteArray &status, const QByteArray &body) {
    QObject::disconnect(socket, &QTcpSocket::readyRead, nullptr, nullptr);
    socket->write(QByteArrayLiteral("HTTP/1.1 ") + status
                  + QByteArrayLiteral("\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: ")
                  + QByteArray::number(body.size())
                  + QByteArrayLiteral("\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n") + body);
    socket->disconnectFromHost();
}

} // namespace

LoopbackListener::LoopbackListener(QObject *keeper, QObject *parent) : QObject(parent), m_keeper(keeper) {
    connect(&m_server, &QTcpServer::newConnection, this, &LoopbackListener::accept);
}

bool LoopbackListener::listen(const Kivi::Endpoints &endpoints) {
    m_base = endpoints.loopback().toLatin1();
    return m_server.listen(QHostAddress::LocalHost, endpoints.loopbackPort);
}

void LoopbackListener::accept() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        socket->setParent(m_keeper);
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        auto request = std::make_shared<QByteArray>();
        // The browser gets its page even if the sign-in has ended meanwhile.
        const auto read = [self = QPointer<LoopbackListener>(this), socket, request, base = m_base] {
            if (socket->state() != QAbstractSocket::ConnectedState)
                return;
            request->append(socket->readAll());
            const qsizetype lineEnd = request->indexOf("\r\n");
            if (lineEnd < 0) {
                if (request->size() > 65536) {
                    QObject::disconnect(socket, &QTcpSocket::readyRead, nullptr, nullptr);
                    socket->disconnectFromHost();
                }
                return;
            }
            const QList<QByteArray> line = request->left(lineEnd).split(' ');
            if (line.size() < 2 || !line.at(1).startsWith('/')) {
                answer(socket, "400 Bad Request", "bad request");
                return;
            }
            const QUrl url = QUrl::fromEncoded(base + line.at(1));
            if (line.at(0) != "GET" || url.path().compare(QStringLiteral("/callback"), Qt::CaseInsensitive) != 0) {
                answer(socket, "404 Not Found", "not found");
                return;
            }
            answer(socket, "200 OK", page(!parseOAuthCallback(url).code.isEmpty()));
            if (self && self->onCallback)
                self->onCallback(url);
        };
        connect(socket, &QTcpSocket::readyRead, socket, read);
        if (socket->bytesAvailable() > 0)
            read();
    }
}

} // namespace kivi::account
