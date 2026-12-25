#include "account/auth.h"

#include "core/paths.h"
#include "take/protocol.h"
#include "store/securestore.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace {

const QString kKratosBase = QStringLiteral("https://login.sarvam.ai/identity/");
const QString kOrgBase = QStringLiteral("https://auth.sarvam.ai/");
const QString kKiviLandingUrl = QStringLiteral("https://kivi.sarvam.ai/auth/done/windows");
const QString kKiviCallback = QStringLiteral("http://127.0.0.1:51234/callback");

QString jsonString(const QJsonObject &object, const char *key) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isString() ? value.toString() : QString();
}

QString errorMessageFrom(const QJsonObject &json, const QString &networkError, int status) {
    const QJsonObject ui = json.value(QStringLiteral("ui")).toObject();
    const QJsonArray messages = ui.value(QStringLiteral("messages")).toArray();
    if (!messages.isEmpty()) {
        const QString text = messages.first().toObject().value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
            return text;
    }
    const QString message = jsonString(json, "message");
    if (!message.isEmpty())
        return message;
    const QString errorDescription = jsonString(json, "error_description");
    if (!errorDescription.isEmpty())
        return errorDescription;
    if (status == 401 || status == 403)
        return QStringLiteral("That email and password don't match.");
    if (status == 429)
        return QStringLiteral("Too many attempts. Wait a moment and try again.");
    if (status > 0)
        return QStringLiteral("Sarvam returned HTTP %1.").arg(status);
    if (networkError.contains(QStringLiteral("aborted"), Qt::CaseInsensitive))
        return QStringLiteral("Sarvam took too long to answer.");
    return networkError.isEmpty() ? QStringLiteral("Could not reach Sarvam.") : networkError;
}

QString normalizeTimestamp(const QString &text) {
    static const QRegularExpression fraction(QStringLiteral("\\.(\\d{3})\\d+"));
    QString normalized = text;
    normalized.replace(fraction, QStringLiteral(".\\1"));
    return normalized;
}

QDateTime parseExpiry(const QString &text) {
    const QString normalized = normalizeTimestamp(text);
    QDateTime value = QDateTime::fromString(normalized, Qt::ISODateWithMs);
    if (!value.isValid())
        value = QDateTime::fromString(normalized, Qt::ISODate);
    if (!value.isValid())
        return QDateTime::currentDateTimeUtc().addSecs(900);
    return value.toUTC();
}

QDateTime parseKratosTime(const QString &text) {
    const QString normalized = normalizeTimestamp(text);
    QDateTime value = QDateTime::fromString(normalized, Qt::ISODateWithMs);
    if (!value.isValid())
        value = QDateTime::fromString(normalized, Qt::ISODate);
    return value.isValid() ? value.toUTC() : QDateTime();
}

void parseOrgJwtClaims(const QString &jwt, QString *orgId, QString *workspaceId) {
    if (orgId)
        orgId->clear();
    if (workspaceId)
        workspaceId->clear();
    const QStringList parts = jwt.split(QLatin1Char('.'));
    if (parts.size() < 2)
        return;
    QByteArray payload = QByteArray::fromBase64(
        parts.at(1).toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const QJsonDocument document = QJsonDocument::fromJson(payload);
    if (!document.isObject())
        return;
    const QJsonObject object = document.object();
    if (orgId)
        *orgId = jsonString(object, "org_id");
    if (workspaceId)
        *workspaceId = jsonString(object, "workspace_id");
}

QJsonObject tenantOf(const QString &jwt) {
    QString orgId;
    QString workspaceId;
    parseOrgJwtClaims(jwt, &orgId, &workspaceId);
    QJsonObject tenant;
    if (!orgId.isEmpty())
        tenant.insert(QStringLiteral("org_id"), orgId);
    if (!workspaceId.isEmpty())
        tenant.insert(QStringLiteral("workspace_id"), workspaceId);
    return tenant;
}

bool openExternalUrl(const QString &url) {
    const QString opener = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (!opener.isEmpty() && QProcess::startDetached(opener, {url}))
        return true;
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    return !gio.isEmpty() && QProcess::startDetached(gio, {QStringLiteral("open"), url});
}

QByteArray callbackPage(bool signedIn) {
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

void writeHttpResponse(QTcpSocket *socket, const QByteArray &status, const QByteArray &body) {
    const QByteArray response = QByteArrayLiteral("HTTP/1.1 ") + status
                                + QByteArrayLiteral("\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: ")
                                + QByteArray::number(body.size())
                                + QByteArrayLiteral("\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n") + body;
    socket->write(response);
    socket->disconnectFromHost();
}

} // namespace

namespace KiviAuth {

QString percentEncode(const QString &value) {
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

QString loginFlowUrl(const QString &returnTo) {
    return kKratosBase + QStringLiteral("self-service/login/api?return_to=") + percentEncode(returnTo)
           + QStringLiteral("&return_session_token_exchange_code=true");
}

QString googleStartUrl(const QString &redirectUrl) {
    return QStringLiteral("https://kivi.sarvam.ai/auth/google/start?to=") + percentEncode(redirectUrl);
}

QString tokenExchangeUrl(const QString &initCode, const QString &returnToCode) {
    return kKratosBase + QStringLiteral("sessions/token-exchange?init_code=") + percentEncode(initCode)
           + QStringLiteral("&return_to_code=") + percentEncode(returnToCode);
}

void parseOAuthCallback(const QUrl &url, QString *code, QString *error, QString *flow) {
    if (code)
        code->clear();
    if (error)
        error->clear();
    if (flow)
        flow->clear();
    const QString query = url.query(QUrl::FullyEncoded);
    for (const QString &item : query.split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
        const int equals = item.indexOf(QLatin1Char('='));
        const QString key = QUrl::fromPercentEncoding(item.left(equals).toUtf8());
        const QString value = equals >= 0 ? QUrl::fromPercentEncoding(item.mid(equals + 1).toUtf8()) : QString();
        if (key == QLatin1String("code") && code)
            *code = value;
        else if (key == QLatin1String("error") && error)
            *error = value;
        else if (key == QLatin1String("flow") && flow)
            *flow = value;
    }
}

} // namespace KiviAuth

AuthClient::AuthClient(QObject *parent, const QString &credentialsFile)
    : QObject(parent),
      m_credentialsFile(credentialsFile.isEmpty() ? KiviPaths::credentialsFile() : credentialsFile) {}

QString AuthClient::secretKey() const {
    const QByteArray hash = QCryptographicHash::hash(
        QFileInfo(m_credentialsFile).absoluteFilePath().toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("auth-") + QString::fromLatin1(hash.toHex().left(20));
}

bool AuthClient::useKeyring() const {
    // Keep test/custom credential files self-contained and never touch the
    // user's keyring for them; the default live session uses Secret Service.
    return m_credentialsFile == KiviPaths::credentialsFile() && Kivi::SecureStore::keyringAvailable();
}

void AuthClient::applyOrgJwtClaims(const QString &jwt) {
    QString orgId;
    QString workspaceId;
    parseOrgJwtClaims(jwt, &orgId, &workspaceId);
    if (!orgId.isEmpty())
        m_orgId = orgId;
    if (!workspaceId.isEmpty())
        m_workspaceId = workspaceId;
}

bool AuthClient::secretsCleared() const {
    if (useKeyring() && !Kivi::SecureStore::keyringLookup(secretKey()).isEmpty())
        return false;
    if (!useKeyring() && QFileInfo::exists(m_credentialsFile))
        return false;
    return !signedIn();
}

bool AuthClient::loadSaved() {
    QByteArray raw;
    bool fromKeyring = false;
    if (useKeyring()) {
        const QString stored = Kivi::SecureStore::keyringLookup(secretKey());
        if (!stored.isEmpty()) {
            raw = stored.toUtf8();
            fromKeyring = true;
        }
    }
    if (raw.isEmpty()) {
        QFile file(m_credentialsFile);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        raw = file.readAll();
    }
    const QJsonDocument document = QJsonDocument::fromJson(raw);
    if (!document.isObject())
        return false;
    const QJsonObject object = document.object();
    m_sessionToken = jsonString(object, "sessionToken");
    m_orgJwt = jsonString(object, "orgJwt");
    m_orgJwtExpires = parseExpiry(jsonString(object, "orgJwtExpires"));
    m_email = jsonString(object, "email");
    m_name = jsonString(object, "name");
    m_userId = jsonString(object, "userId");
    m_orgId = jsonString(object, "orgId");
    m_workspaceId = jsonString(object, "workspaceId");
    applyOrgJwtClaims(m_orgJwt);
    if (!fromKeyring && useKeyring() && signedIn()) {
        if (Kivi::SecureStore::keyringStore(secretKey(), QString::fromUtf8(raw)))
            QFile::remove(m_credentialsFile);
    }
    return signedIn();
}

bool AuthClient::save() const {
    const QJsonObject object{
        {QStringLiteral("sessionToken"), m_sessionToken},
        {QStringLiteral("orgJwt"), m_orgJwt},
        {QStringLiteral("orgJwtExpires"), m_orgJwtExpires.toString(Qt::ISODateWithMs)},
        {QStringLiteral("email"), m_email},
        {QStringLiteral("name"), m_name},
        {QStringLiteral("userId"), m_userId},
        {QStringLiteral("orgId"), m_orgId},
        {QStringLiteral("workspaceId"), m_workspaceId},
    };
    const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (useKeyring()
        && Kivi::SecureStore::keyringStore(secretKey(), QString::fromUtf8(payload))) {
        QFile::remove(m_credentialsFile);
        return true;
    }
    KiviPaths::ensureDir(QFileInfo(m_credentialsFile).absolutePath());
    QSaveFile file(m_credentialsFile);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(payload);
    if (!file.commit())
        return false;
    QFile::setPermissions(m_credentialsFile, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

void AuthClient::clear() {
    m_sessionToken.clear();
    m_orgJwt.clear();
    m_orgJwtExpires = QDateTime();
    m_email.clear();
    m_name.clear();
    m_userId.clear();
    m_orgId.clear();
    m_workspaceId.clear();
    m_otpFlow = FlowInfo();
    m_otpEmail.clear();
    if (useKeyring())
        Kivi::SecureStore::keyringClear(secretKey());
    QFile::remove(m_credentialsFile);
    emit signedInChanged();
}

void AuthClient::request(const QByteArray &method, const QString &url, const QByteArray &body,
                         const QList<QPair<QByteArray, QByteArray>> &headers, HttpCallback callback,
                         int timeoutMs) {
    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("User-Agent",
                         QByteArray("Kivi/") + Kivi::kClientVersion + QByteArrayLiteral(" (Windows NT 10.0; X64)"));
    for (const auto &header : headers)
        request.setRawHeader(header.first, header.second);
    QNetworkReply *reply = m_network.sendCustomRequest(request, method, body);
    auto finished = std::make_shared<bool>(false);
    QTimer::singleShot(timeoutMs, reply, [reply] {
        if (reply->isRunning())
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [reply, finished, callback] {
        if (*finished) {
            reply->deleteLater();
            return;
        }
        *finished = true;
        HttpResponse response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        response.raw = raw;
        const QJsonDocument document = QJsonDocument::fromJson(raw);
        if (document.isObject())
            response.json = document.object();
        response.ok = reply->error() == QNetworkReply::NoError && response.status >= 200 && response.status < 300;
        if (!response.ok)
            response.error = errorMessageFrom(response.json, reply->errorString(), response.status);
        reply->deleteLater();
        callback(response);
    });
}

void AuthClient::startLoginFlow(FlowCallback callback) {
    request(QByteArrayLiteral("GET"), kKratosBase + QStringLiteral("self-service/login/api"), {}, {}, [callback](const HttpResponse &response) {
        if (!response.ok) {
            callback(false, FlowInfo(), response.error);
            return;
        }
        FlowInfo flow;
        flow.id = jsonString(response.json, "id");
        flow.actionUrl = response.json.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
        flow.exchangeCode = jsonString(response.json, "session_token_exchange_code");
        if (flow.actionUrl.isEmpty()) {
            callback(false, FlowInfo(), QStringLiteral("Could not start sign-in with Sarvam."));
            return;
        }
        callback(true, flow, QString());
    });
}

void AuthClient::requestEmailOtp(const QString &email, Callback callback) {
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty() || !trimmed.contains(QLatin1Char('@'))) {
        callback(false, QStringLiteral("Enter your email address first."));
        return;
    }
    startLoginFlow([this, trimmed, callback](bool ok, const FlowInfo &flow, const QString &error) {
        if (!ok) {
            callback(false, error);
            return;
        }
        const QJsonObject body{
            {QStringLiteral("method"), QStringLiteral("code")},
            {QStringLiteral("identifier"), trimmed},
        };
        request(QByteArrayLiteral("POST"), flow.actionUrl, QJsonDocument(body).toJson(QJsonDocument::Compact), {},
                [this, trimmed, flow, callback](const HttpResponse &response) {
                    if (!response.ok) {
                        callback(false, response.error);
                        return;
                    }
                    FlowInfo updated = flow;
                    const QString id = jsonString(response.json, "id");
                    const QString action = response.json.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
                    if (!id.isEmpty())
                        updated.id = id;
                    if (!action.isEmpty())
                        updated.actionUrl = action;
                    m_otpFlow = updated;
                    m_otpEmail = trimmed;
                    callback(true, QString());
                });
    });
}

void AuthClient::submitEmailOtp(const QString &code, Callback callback) {
    const QString trimmed = code.trimmed();
    if (m_otpEmail.isEmpty() || m_otpFlow.actionUrl.isEmpty()) {
        callback(false, QStringLiteral("Request a code first."));
        return;
    }
    if (trimmed.isEmpty()) {
        callback(false, QStringLiteral("Enter the code from your email."));
        return;
    }
    const QJsonObject body{
        {QStringLiteral("method"), QStringLiteral("code")},
        {QStringLiteral("identifier"), m_otpEmail},
        {QStringLiteral("code"), trimmed},
    };
    const QString email = m_otpEmail;
    request(QByteArrayLiteral("POST"), m_otpFlow.actionUrl, QJsonDocument(body).toJson(QJsonDocument::Compact), {},
            [this, email, callback](const HttpResponse &response) {
                if (!response.ok) {
                    callback(false, response.error);
                    return;
                }
                const QString token = jsonString(response.json, "session_token");
                if (token.isEmpty()) {
                    callback(false, QStringLiteral("Sarvam did not return a session token."));
                    return;
                }
                if (m_email.isEmpty())
                    m_email = email;
                completeLogin(token, callback);
            });
}

void AuthClient::signInWithPassword(const QString &email, const QString &password, Callback callback) {
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty() || password.isEmpty()) {
        callback(false, QStringLiteral("Enter your email and password."));
        return;
    }
    startLoginFlow([this, trimmed, password, callback](bool ok, const FlowInfo &flow, const QString &error) {
        if (!ok) {
            callback(false, error);
            return;
        }
        const QJsonObject body{
            {QStringLiteral("method"), QStringLiteral("password")},
            {QStringLiteral("identifier"), trimmed},
            {QStringLiteral("password"), password},
        };
        request(QByteArrayLiteral("POST"), flow.actionUrl, QJsonDocument(body).toJson(QJsonDocument::Compact), {},
                [this, trimmed, callback](const HttpResponse &response) {
                    if (!response.ok) {
                        callback(false, response.error);
                        return;
                    }
                    const QString token = jsonString(response.json, "session_token");
                    if (token.isEmpty()) {
                        callback(false, QStringLiteral("Sarvam did not return a session token."));
                        return;
                    }
                    m_email = trimmed;
                    completeLogin(token, callback);
                });
    });
}

void AuthClient::completeLogin(const QString &sessionToken, Callback callback) {
    request(QByteArrayLiteral("GET"), kKratosBase + QStringLiteral("sessions/whoami"), {},
            {{QByteArrayLiteral("X-Session-Token"), sessionToken.toUtf8()}},
            [this, sessionToken, callback](const HttpResponse &response) {
                if (!response.ok) {
                    callback(false, response.error);
                    return;
                }
                const QJsonObject identity = response.json.value(QStringLiteral("identity")).toObject();
                const QJsonObject traits = identity.value(QStringLiteral("traits")).toObject();
                const QString userId = jsonString(identity, "id");
                const QString email = jsonString(traits, "email");
                const QString name = jsonString(traits, "name");
                mintOrgJwt(sessionToken, {}, [this, sessionToken, userId, email, name, callback](bool ok, const QString &bearer, const QString &error) {
                    if (!ok) {
                        callback(false, error);
                        return;
                    }
                    m_sessionToken = sessionToken;
                    m_orgJwt = bearer;
                    m_email = email.isEmpty() ? m_email : email;
                    m_name = name;
                    m_userId = userId.isEmpty() ? m_userId : userId;
                    applyOrgJwtClaims(bearer);
                    m_otpFlow = FlowInfo();
                    m_otpEmail.clear();
                    if (!save()) {
                        callback(false, QStringLiteral("Could not save your sign-in."));
                        return;
                    }
                    emit signedInChanged();
                    callback(true, QString());
                });
            });
}

bool AuthClient::googleCurrent(int generation) const {
    return m_googleActive && generation == m_googleGeneration;
}

void AuthClient::cancelGoogleSignIn() {
    ++m_googleGeneration;
    m_googleActive = false;
    m_googleCallbackReceived = false;
    m_googleCallback = nullptr;
    if (m_googleServer) {
        m_googleServer->close();
        m_googleServer->deleteLater();
        m_googleServer = nullptr;
    }
    if (m_googleTimeout) {
        m_googleTimeout->stop();
        m_googleTimeout->deleteLater();
        m_googleTimeout = nullptr;
    }
    m_googleInitCode.clear();
    m_googleIssuedAt = QDateTime();
}

void AuthClient::finishGoogle(int generation, bool ok, const QString &error) {
    if (!googleCurrent(generation))
        return;
    Callback callback = m_googleCallback;
    cancelGoogleSignIn();
    if (callback)
        callback(ok, error);
}

void AuthClient::failGoogle(int generation, const QString &error) {
    finishGoogle(generation, false, error);
}

void AuthClient::onGoogleConnection(int generation) {
    if (!m_googleServer || !googleCurrent(generation))
        return;
    while (m_googleServer->hasPendingConnections()) {
        QTcpSocket *socket = m_googleServer->nextPendingConnection();
        // Keep the reply alive when the listener itself is closed/deleted in
        // the callback handler, before the browser has read the page.
        socket->setParent(this);
        auto buffer = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled, generation] {
            readGoogleHttp(socket, buffer, handled, generation);
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        if (socket->bytesAvailable() > 0)
            readGoogleHttp(socket, buffer, handled, generation);
    }
}

void AuthClient::readGoogleHttp(QTcpSocket *socket, const std::shared_ptr<QByteArray> &buffer,
                                const std::shared_ptr<bool> &handled, int generation) {
    if (*handled)
        return;
    buffer->append(socket->readAll());
    const int lineEnd = buffer->indexOf("\r\n");
    if (lineEnd < 0) {
        if (buffer->size() > 65536) {
            *handled = true;
            socket->disconnectFromHost();
        }
        return;
    }
    const QList<QByteArray> parts = buffer->left(lineEnd).split(' ');
    if (parts.size() < 2 || !parts.at(1).startsWith('/')) {
        *handled = true;
        writeHttpResponse(socket, QByteArrayLiteral("400 Bad Request"), QByteArrayLiteral("bad request"));
        return;
    }
    *handled = true;
    const QByteArray method = parts.at(0);
    const QUrl url = QUrl::fromEncoded("http://127.0.0.1:51234" + parts.at(1));
    if (url.path().compare(QStringLiteral("/favicon.ico"), Qt::CaseInsensitive) == 0) {
        writeHttpResponse(socket, QByteArrayLiteral("404 Not Found"), QByteArrayLiteral("not found"));
        return;
    }
    if (method == "GET" && url.path().compare(QStringLiteral("/callback"), Qt::CaseInsensitive) == 0) {
        QString code;
        QString error;
        QString flow;
        KiviAuth::parseOAuthCallback(url, &code, &error, &flow);
        writeHttpResponse(socket, QByteArrayLiteral("200 OK"), callbackPage(!code.isEmpty()));
        handleGoogleCallback(generation, code, error, flow);
        return;
    }
    writeHttpResponse(socket, QByteArrayLiteral("404 Not Found"), QByteArrayLiteral("not found"));
}

void AuthClient::handleGoogleCallback(int generation, const QString &code, const QString &error, const QString &flow) {
    if (!googleCurrent(generation) || m_googleCallbackReceived)
        return;
    m_googleCallbackReceived = true;
    if (m_googleServer)
        m_googleServer->close();
    if (!error.isEmpty()) {
        if (error.compare(QStringLiteral("access_denied"), Qt::CaseInsensitive) == 0)
            finishGoogle(generation, false, QString());
        else
            failGoogle(generation, QStringLiteral("Couldn't complete Google sign-in. Try again."));
        return;
    }
    if (code.isEmpty()) {
        Q_UNUSED(flow);
        failGoogle(generation, QStringLiteral("This email already has a Kivi account. Sign in with your email and password below instead."));
        return;
    }
    request(QByteArrayLiteral("GET"), KiviAuth::tokenExchangeUrl(m_googleInitCode, code), {}, {},
            [this, generation](const HttpResponse &response) {
                if (!googleCurrent(generation))
                    return;
                if (!response.ok) {
                    failGoogle(generation, QStringLiteral("Could not finish Kivi sign-in: %1").arg(response.error));
                    return;
                }
                const QString token = jsonString(response.json, "session_token");
                if (token.isEmpty()) {
                    failGoogle(generation, QStringLiteral("Sarvam did not return a session token."));
                    return;
                }
                const QDateTime authenticatedAt = parseKratosTime(
                    response.json.value(QStringLiteral("session")).toObject().value(QStringLiteral("authenticated_at")).toString());
                if (m_googleIssuedAt.isValid() && authenticatedAt.isValid() && authenticatedAt < m_googleIssuedAt.addSecs(-5)) {
                    failGoogle(generation, QStringLiteral("Your browser is already signed in to a Sarvam account, so Kivi couldn't tell which Google account you picked. Sign out at platform.sarvam.ai and try again, or use email and password below."));
                    return;
                }
                completeLogin(token, [this, generation](bool ok, const QString &error) {
                    if (!googleCurrent(generation))
                        return;
                    if (!ok) {
                        failGoogle(generation, error);
                        return;
                    }
                    finishGoogle(generation, true, QString());
                });
            });
}

void AuthClient::signInWithGoogle(Callback callback) {
    cancelGoogleSignIn();
    const int generation = m_googleGeneration;
    m_googleActive = true;
    m_googleCallbackReceived = false;
    m_googleCallback = std::move(callback);

    m_googleServer = new QTcpServer(this);
    connect(m_googleServer, &QTcpServer::newConnection, this, [this, generation] { onGoogleConnection(generation); });
    if (!m_googleServer->listen(QHostAddress::LocalHost, 51234)) {
        failGoogle(generation, QStringLiteral("Could not start Kivi sign-in: port 51234 is already in use. Close any other Kivi window and try again."));
        return;
    }

    m_googleTimeout = new QTimer(this);
    m_googleTimeout->setSingleShot(true);
    connect(m_googleTimeout, &QTimer::timeout, this, [this, generation] {
        failGoogle(generation, QStringLiteral("Google sign-in didn't finish in your browser. Try again."));
    });
    m_googleTimeout->start(10 * 60 * 1000);

    request(QByteArrayLiteral("GET"), kKiviLandingUrl, {}, {},
            [this, generation](const HttpResponse &probe) {
                if (!googleCurrent(generation))
                    return;
                if (!probe.ok || !probe.raw.contains(kKiviCallback.toLatin1())) {
                    failGoogle(generation, QStringLiteral("Kivi sign-in is unavailable right now. Check your connection and try again."));
                    return;
                }
                request(QByteArrayLiteral("GET"), KiviAuth::loginFlowUrl(kKiviLandingUrl), {}, {},
                        [this, generation](const HttpResponse &flowResponse) {
                            if (!googleCurrent(generation))
                                return;
                            if (!flowResponse.ok) {
                                failGoogle(generation, flowResponse.error);
                                return;
                            }
                            const QString action = flowResponse.json.value(QStringLiteral("ui")).toObject().value(QStringLiteral("action")).toString();
                            const QString initCode = jsonString(flowResponse.json, "session_token_exchange_code");
                            if (action.isEmpty() || initCode.isEmpty()) {
                                failGoogle(generation, QStringLiteral("Kivi did not return a sign-in flow."));
                                return;
                            }
                            m_googleInitCode = initCode;
                            m_googleIssuedAt = parseKratosTime(jsonString(flowResponse.json, "issued_at"));
                            const QJsonObject body{{QStringLiteral("method"), QStringLiteral("oidc")},
                                                   {QStringLiteral("provider"), QStringLiteral("google")}};
                            request(QByteArrayLiteral("POST"), action, QJsonDocument(body).toJson(QJsonDocument::Compact), {},
                                    [this, generation](const HttpResponse &oidc) {
                                        if (!googleCurrent(generation))
                                            return;
                                        if (oidc.status == 422) {
                                            QString redirect = jsonString(oidc.json, "redirect_browser_to");
                                            if (redirect.isEmpty()) {
                                                failGoogle(generation, QStringLiteral("Kivi did not return a Google sign-in link."));
                                                return;
                                            }
                                            redirect += (redirect.contains(QLatin1Char('?')) ? QStringLiteral("&") : QStringLiteral("?"))
                                                        + QStringLiteral("prompt=select_account");
                                            if (!openExternalUrl(KiviAuth::googleStartUrl(redirect))) {
                                                failGoogle(generation, QStringLiteral("Could not open your browser for Google sign-in."));
                                                return;
                                            }
                                            return;
                                        }
                                        if (oidc.ok) {
                                            if (m_googleServer)
                                                m_googleServer->close();
                                            const QString token = jsonString(oidc.json, "session_token");
                                            if (token.isEmpty()) {
                                                failGoogle(generation, QStringLiteral("Sarvam did not return a session token."));
                                                return;
                                            }
                                            completeLogin(token, [this, generation](bool ok, const QString &error) {
                                                if (!googleCurrent(generation))
                                                    return;
                                                if (!ok) {
                                                    failGoogle(generation, error);
                                                    return;
                                                }
                                                finishGoogle(generation, true, QString());
                                            });
                                            return;
                                        }
                                        failGoogle(generation, oidc.error);
                                    });
                        });
            },
            3000);
}

void AuthClient::mintOrgJwt(const QString &sessionToken, const QJsonObject &tenant, BearerCallback callback,
                            int attempt) {
    request(QByteArrayLiteral("POST"), kOrgBase + QStringLiteral("api/v2/auth/jwt"),
            QJsonDocument(tenant).toJson(QJsonDocument::Compact),
            {{QByteArrayLiteral("X-Session-Token"), sessionToken.toUtf8()}},
            [this, sessionToken, tenant, callback, attempt](const HttpResponse &response) {
                if (!response.ok) {
                    const QString code = response.status == 403 ? jsonString(response.json, "error") : QString();
                    const bool notMember = code == QLatin1String("NOT_AN_ORG_MEMBER");
                    if (notMember && attempt < 2) {
                        QTimer::singleShot(attempt == 0 ? 300 : 700, this, [this, sessionToken, tenant, callback, attempt] {
                            mintOrgJwt(sessionToken, tenant, callback, attempt + 1);
                        });
                        return;
                    }
                    if (!tenant.isEmpty() && (notMember || code == QLatin1String("WORKSPACE_ACCESS_DENIED"))) {
                        mintOrgJwt(sessionToken, {}, callback);
                        return;
                    }
                    callback(false, QString(), QStringLiteral("Could not start your Kivi session: %1").arg(response.error));
                    return;
                }
                const QString token = jsonString(response.json, "token");
                if (token.isEmpty()) {
                    callback(false, QString(), QStringLiteral("Sarvam did not return a Kivi session token."));
                    return;
                }
                m_orgJwt = token;
                m_orgJwtExpires = parseExpiry(jsonString(response.json, "expires_at"));
                const QString previousOrgId = m_orgId;
                const QString previousWorkspaceId = m_workspaceId;
                parseOrgJwtClaims(token, &m_orgId, &m_workspaceId);
                if (signedIn()) {
                    save();
                    if (m_orgId != previousOrgId || m_workspaceId != previousWorkspaceId)
                        emit tenantChanged();
                }
                callback(true, token, QString());
            });
}

void AuthClient::currentBearer(BearerCallback callback) {
    if (!signedIn()) {
        callback(false, QString(), QStringLiteral("Not signed in."));
        return;
    }
    if (!m_orgJwt.isEmpty() && m_orgJwtExpires.isValid()
        && m_orgJwtExpires > QDateTime::currentDateTimeUtc().addSecs(120)) {
        callback(true, m_orgJwt, QString());
        return;
    }
    mintOrgJwt(m_sessionToken, tenantOf(m_orgJwt), callback);
}

void AuthClient::forceRefreshBearer(BearerCallback callback) {
    if (!signedIn()) {
        callback(false, QString(), QStringLiteral("Not signed in."));
        return;
    }
    mintOrgJwt(m_sessionToken, tenantOf(m_orgJwt), callback);
}

void AuthClient::signOut() {
    cancelGoogleSignIn();
    const QString token = m_sessionToken;
    clear();
    if (token.isEmpty())
        return;
    const QJsonObject body{{QStringLiteral("session_token"), token}};
    request(QByteArrayLiteral("DELETE"), kKratosBase + QStringLiteral("self-service/logout/api"),
            QJsonDocument(body).toJson(QJsonDocument::Compact), {}, [](const HttpResponse &) {});
}
