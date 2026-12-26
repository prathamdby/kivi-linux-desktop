#pragma once

#include <QPointer>

#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QProcess>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QFile>
#include <QDir>

#include <functional>
#include <memory>

namespace support {

class FakeJsonServer : public QObject {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QMap<QByteArray, QByteArray> headers;
        QByteArray body;
    };
    struct Response {
        int status = 200;
        QByteArray body = "{}";
    };

    FakeJsonServer() {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                auto done = std::make_shared<bool>(false);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, done] {
                    if (*done)
                        return;
                    buffer->append(socket->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
                    if (lines.isEmpty())
                        return;
                    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
                    if (requestLine.size() < 2)
                        return;
                    Request request;
                    request.method = requestLine.at(0);
                    request.path = requestLine.at(1);
                    int contentLength = 0;
                    for (int i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines.at(i).trimmed();
                        const int colon = line.indexOf(':');
                        if (colon <= 0)
                            continue;
                        const QByteArray key = line.left(colon).trimmed().toLower();
                        const QByteArray value = line.mid(colon + 1).trimmed();
                        request.headers.insert(key, value);
                        if (key == "content-length")
                            contentLength = value.toInt();
                    }
                    const int bodyStart = headerEnd + 4;
                    if (buffer->size() < bodyStart + contentLength)
                        return;
                    request.body = buffer->mid(bodyStart, contentLength);
                    *done = true;
                    requests.append(request);
                    const Response response = respond ? respond(request) : Response();
                    QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status)
                                     + (response.status >= 200 && response.status < 300 ? " OK" : " Error")
                                     + "\r\nContent-Type: application/json\r\nContent-Length: "
                                     + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n"
                                     + response.body;
                    socket->write(raw);
                    socket->flush();
                    socket->disconnectFromHost();
                    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                });
            }
        });
    }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort())); }

    QTcpServer m_server;
    QList<Request> requests;
    std::function<Response(const Request &)> respond;
};

class FakeDictationServer : public QObject {
public:
    explicit FakeDictationServer(const QString &name) : m_server(name, QWebSocketServer::NonSecureMode) {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QWebSocketServer::newConnection, this, [this] {
            QWebSocket *ws = m_server.nextPendingConnection();
            client = ws;
            connect(ws, &QWebSocket::disconnected, this, [this, ws] {
                if (client == ws)
                    client = nullptr;
            });
            ws->sendTextMessage(QStringLiteral(
                "{\"type\":\"ack\",\"session_id\":\"sess-test\",\"audio_protocols\":[\"addressed_pcm_v1\"]}"));
            connect(ws, &QWebSocket::textMessageReceived, this, [this, ws](const QString &text) {
                const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
                const QString type = object.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("context")) {
                    sawContext = true;
                    ws->sendTextMessage(QStringLiteral(
                        "{\"type\":\"ready\",\"session_id\":\"sess-test\",\"audio_protocol\":\"addressed_pcm_v1\","
                        "\"socket_generation\":1,\"replay_from_sequence\":0}"));
                } else if (type == QLatin1String("end_of_speech")) {
                    const QJsonObject manifest = object.value(QStringLiteral("audio_manifest")).toObject();
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("audio_complete")},
                        {QStringLiteral("socket_generation"), 1},
                        {QStringLiteral("frame_count"), manifest.value(QStringLiteral("frame_count")).toInt()},
                        {QStringLiteral("pcm_sha256"), manifest.value(QStringLiteral("pcm_sha256")).toString()},
                    }).toJson(QJsonDocument::Compact)));
                    if (finalFor) {
                        ws->sendTextMessage(QString::fromUtf8(
                            QJsonDocument(finalFor(object)).toJson(QJsonDocument::Compact)));
                    }
                }
            });
        });
    }

    QString wsUrl() const {
        return QStringLiteral("ws://127.0.0.1:%1/v1/dictate/stream").arg(m_server.serverPort());
    }

    QWebSocketServer m_server;
    QWebSocket *client = nullptr;
    bool sawContext = false;
    std::function<QJsonObject(const QJsonObject &)> finalFor;
};

// Stands in for every *.sarvam.ai host: an HTTPS CONNECT proxy with a throwaway
// certificate, so tests never reach the real service.
class FakeSarvam : public QTcpServer {
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QByteArray body;
        QMap<QByteArray, QByteArray> headers;
    };
    struct Response {
        int status = 200;
        QByteArray body = "{}";
        int delayMs = 0;
        bool hold = false;
    };

    class ProxyFactory : public QNetworkProxyFactory {
    public:
        explicit ProxyFactory(quint16 port) : m_port(port) {}
        QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery &query) override {
            if (query.peerHostName().endsWith(QStringLiteral("sarvam.ai")))
                return {QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), m_port)};
            return {QNetworkProxy(QNetworkProxy::NoProxy)};
        }

    private:
        quint16 m_port;
    };

    // Sends every sarvam.ai connection to a port nothing listens on, which is
    // where it goes whenever no FakeSarvam is running.
    static bool block() {
        QNetworkProxyFactory::setApplicationProxyFactory(new ProxyFactory(9));
        return true;
    }

    bool start(const QString &dir) {
        if (!QDir().mkpath(dir))
            return false;
        QProcess openssl;
        openssl.start(QStringLiteral("openssl"),
                      {"req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=kivi-test",
                       "-addext", "subjectAltName=DNS:auth.sarvam.ai,DNS:login.sarvam.ai,DNS:kivi.sarvam.ai",
                       "-keyout", dir + "/key.pem", "-out", dir + "/cert.pem"});
        if (!openssl.waitForFinished(20000) || openssl.exitCode() != 0)
            return false;
        QFile certFile(dir + "/cert.pem");
        QFile keyFile(dir + "/key.pem");
        if (!certFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly))
            return false;
        m_certificate = QSslCertificate(certFile.readAll());
        m_key = QSslKey(keyFile.readAll(), QSsl::Rsa);
        if (!listen(QHostAddress::LocalHost, 0))
            return false;
        m_previous = QSslConfiguration::defaultConfiguration();
        QSslConfiguration trusting = m_previous;
        trusting.addCaCertificate(m_certificate);
        QSslConfiguration::setDefaultConfiguration(trusting);
        QNetworkProxyFactory::setApplicationProxyFactory(new ProxyFactory(serverPort()));
        m_installed = true;
        return true;
    }

    ~FakeSarvam() override {
        if (!m_installed)
            return;
        block();
        QSslConfiguration::setDefaultConfiguration(m_previous);
    }

    int count(const QByteArray &pathPrefix, const QByteArray &method = "") const {
        int found = 0;
        for (const Request &request : requests)
            if (request.path.startsWith(pathPrefix) && (method.isEmpty() || request.method == method))
                ++found;
        return found;
    }

    void release() {
        for (const auto &send : std::exchange(held, {}))
            send();
    }

    QList<Request> requests;
    std::function<Response(const Request &)> respond;
    QList<std::function<void()>> held;

protected:
    void incomingConnection(qintptr descriptor) override {
        auto *socket = new QSslSocket(this);
        socket->setSocketDescriptor(descriptor);
        auto buffer = std::make_shared<QByteArray>();
        auto answered = std::make_shared<bool>(false);
        connect(socket, &QSslSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QSslSocket::readyRead, socket, [this, socket, buffer, answered] {
            if (*answered)
                return;
            buffer->append(socket->readAll());
            const int headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
            const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
            if (requestLine.size() < 2)
                return;
            if (requestLine.at(0) == "CONNECT") {
                buffer->clear();
                socket->write("HTTP/1.1 200 Connection established\r\n\r\n");
                socket->flush();
                socket->setLocalCertificate(m_certificate);
                socket->setPrivateKey(m_key);
                socket->startServerEncryption();
                return;
            }
            int length = 0;
            QMap<QByteArray, QByteArray> headers;
            for (const QByteArray &line : lines.mid(1)) {
                const int colon = line.indexOf(':');
                if (colon > 0)
                    headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
            }
            length = headers.value("content-length").toInt();
            if (buffer->size() < headerEnd + 4 + length)
                return;
            *answered = true;
            const Request request{requestLine.at(0), requestLine.at(1), buffer->mid(headerEnd + 4, length), headers};
            requests.append(request);
            const Response response = respond ? respond(request) : Response();
            const QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status)
                                   + " Status\r\nContent-Type: application/json\r\nContent-Length: "
                                   + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n"
                                   + response.body;
            // A held reply may be released after the client dropped the request.
            const auto send = [client = QPointer<QSslSocket>(socket), raw] {
                if (!client)
                    return;
                client->write(raw);
                client->disconnectFromHost();
            };
            if (response.hold)
                held.append(send);
            else
                QTimer::singleShot(response.delayMs, socket, send);
        });
    }

private:
    QSslCertificate m_certificate;
    QSslKey m_key;
    QSslConfiguration m_previous;
    bool m_installed = false;
};

inline const bool kSarvamBlocked = FakeSarvam::block();

inline QByteArray compactJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

inline QString fakeOrgJwt(const QJsonObject &claims) {
    return QStringLiteral("e30.%1.x").arg(QString::fromLatin1(
        compactJson(claims).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
}

inline QJsonObject finalMessage(const QString &text, bool degraded = false) {
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("final")},
        {QStringLiteral("formatted_text"), text},
        {QStringLiteral("raw_transcript"), text.toLower()},
        {QStringLiteral("formatting_degraded"), degraded},
        {QStringLiteral("output_suspect"), false},
        {QStringLiteral("resolved_persona"), QStringLiteral("developer")},
        {QStringLiteral("resolved_preset"), QStringLiteral("formal")},
    };
}

// Every token mint takes a while and expires inside the refresh margin, so
// each take stays connecting until the next mint answers.
inline FakeSarvam::Response slowJwtMint(const FakeSarvam::Request &request) {
    if (request.path != "/api/v2/auth/jwt")
        return FakeSarvam::Response();
    const QString expires = QDateTime::currentDateTimeUtc().addSecs(30).toString(Qt::ISODateWithMs);
    return FakeSarvam::Response{200, compactJson({{"token", "org-jwt"}, {"expires_at", expires}}), 700};
}

} // namespace support
