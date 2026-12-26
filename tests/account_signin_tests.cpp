// Sign-in, tokens and the session a person already has.

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTcpServer>
#include <QtTest>

#include "account/auth_session.h"
#include "account/kivi_api.h"
#include "account/oauth_urls.h"
#include "core/client.h"
#include "core/paths.h"

#include "support/fake_account.h"
#include "support/fake_kivi.h"
#include "support/files.h"

using namespace support;

namespace {

const QByteArray kUserAgent = QByteArray("Kivi/") + Kivi::kClientVersion + QByteArray(" (Windows NT 10.0; X64)");
const QByteArray kSessionToken = "session-token";

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject bodyOf(const FakeSarvam::Request &request) {
    return QJsonDocument::fromJson(request.body).object();
}

QMap<QByteArray, QByteArray> appHeaders(const FakeSarvam::Request &request) {
    QMap<QByteArray, QByteArray> kept;
    for (auto it = request.headers.cbegin(); it != request.headers.cend(); ++it) {
        if (it.key() == "content-length" || it.key() == "connection" || it.key() == "accept-encoding"
            || it.key() == "accept-language")
            continue;
        kept.insert(it.key(), it.value());
    }
    return kept;
}

QMap<QByteArray, QByteArray> identityHeaders(const QByteArray &host, const QByteArray &sessionToken = {}) {
    QMap<QByteArray, QByteArray> headers{{"accept", "application/json"},
                                         {"content-type", "application/json"},
                                         {"host", host},
                                         {"user-agent", kUserAgent}};
    if (!sessionToken.isNull())
        headers.insert("x-session-token", sessionToken);
    return headers;
}

QString authKey(const QString &sessionFile) {
    const QByteArray hash = QCryptographicHash::hash(QFileInfo(sessionFile).absoluteFilePath().toUtf8(),
                                                     QCryptographicHash::Sha256);
    return QStringLiteral("auth-") + QString::fromLatin1(hash.toHex().left(20));
}

bool writeExpiredSession(const QString &path, const QJsonObject &claims) {
    return write(path, compactJson({{QStringLiteral("sessionToken"), QStringLiteral("session-token")},
                                    {QStringLiteral("orgJwt"), fakeOrgJwt(claims)},
                                    {QStringLiteral("orgJwtExpires"), QStringLiteral("2020-01-01T00:00:00Z")},
                                    {QStringLiteral("userId"), QStringLiteral("user-1")}}));
}

class RestoredEnv {
public:
    explicit RestoredEnv(const char *name) : m_name(name), m_old(qgetenv(name)), m_had(qEnvironmentVariableIsSet(name)) {
        qunsetenv(name);
    }
    ~RestoredEnv() {
        if (m_had)
            qputenv(m_name.constData(), m_old);
    }

private:
    QByteArray m_name;
    QByteArray m_old;
    bool m_had = false;
};

struct ToolBin {
    QString dir;
    QString log;

    bool install(const QString &name, const QByteArray &script) {
        return QDir().mkpath(dir) && writeExecutable(dir + "/" + name, script);
    }

    QStringList lines() const {
        return QString::fromUtf8(readFile(log)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }
};

bool installOpener(ToolBin &tools) {
    const QByteArray script = "#!/bin/bash\nprintf '%s\\n' \"$1\" >> '" + tools.log.toUtf8() + "'\n";
    return tools.install(QStringLiteral("xdg-open"), script);
}

bool installSecretTool(ToolBin &tools, bool fail) {
    const QByteArray store = (QFileInfo(tools.log).path() + "/keyring").toUtf8();
    QByteArray script = "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + tools.log.toUtf8() + "'\n";
    if (fail)
        script += "exit 1\n";
    else
        script += "store='" + store
                  + "'\nmkdir -p \"$store\"\nkey=\"${!#}\"\ncase $1 in\n"
                    "lookup) cat \"$store/$key\" 2>/dev/null || exit 1 ;;\n"
                    "store) cat >\"$store/$key\" ;;\n"
                    "clear) rm -f \"$store/$key\" ;;\n"
                    "esac\n";
    return QDir().mkpath(QFileInfo(tools.log).path() + "/keyring") && tools.install(QStringLiteral("secret-tool"), script);
}

struct CallbackPage {
    int status = 0;
    QByteArray body;
    QString error;
};

CallbackPage callbackPage(quint16 port, const QString &query) {
    QNetworkAccessManager network;
    QNetworkReply *reply = network.get(QNetworkRequest(
        QUrl(QStringLiteral("http://127.0.0.1:%1/callback?%2").arg(port).arg(query))));
    if (!QTest::qWaitFor([&] { return reply->isFinished(); }, 4000))
        return {0, {}, QStringLiteral("the loopback page did not answer")};
    CallbackPage page{reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(),
                      reply->errorString()};
    reply->deleteLater();
    return page;
}

struct ReplyWait {
    int count = 0;
    bool ok = false;
    Message error;
    Reply reply() {
        return [this](bool ok_, const QJsonObject &, const Message &error_) {
            ++count;
            ok = ok_;
            error = error_;
        };
    }
};

Kivi::Timings fastMints() {
    Kivi::Timings timings;
    timings.account.mintRetryFirst = 1;
    timings.account.mintRetrySecond = 1;
    return timings;
}

} // namespace

class AccountSignInTests : public QObject {
    Q_OBJECT

private slots:
    void oauthSignInUrlsAndCallback() {
        const Kivi::Endpoints endpoints;
        const QString landing = QStringLiteral("https://kivi.sarvam.ai/auth/done/windows");
        QCOMPARE(kivi::account::loginFlowUrl(endpoints, landing),
                 QStringLiteral("https://login.sarvam.ai/identity/self-service/login/api?return_to=https%3A%2F%2Fkivi.sarvam.ai%2Fauth%2Fdone%2Fwindows&return_session_token_exchange_code=true"));
        const QString googleRedirect = QStringLiteral(
            "https://accounts.google.com/o/oauth2/v2/auth?client_id=abc&scope=openid+email&prompt=select_account");
        QCOMPARE(kivi::account::googleStartUrl(endpoints, googleRedirect),
                 QStringLiteral("https://kivi.sarvam.ai/auth/google/start?to=https%3A%2F%2Faccounts.google.com%2Fo%2Foauth2%2Fv2%2Fauth%3Fclient_id%3Dabc%26scope%3Dopenid%2Bemail%26prompt%3Dselect_account"));
        QCOMPARE(kivi::account::tokenExchangeUrl(endpoints, QStringLiteral("init/1"), QStringLiteral("code+2")),
                 QStringLiteral("https://login.sarvam.ai/identity/sessions/token-exchange?init_code=init%2F1&return_to_code=code%2B2"));

        const kivi::account::OAuthCallback code = kivi::account::parseOAuthCallback(
            QUrl(QStringLiteral("http://127.0.0.1:51234/callback?code=abc%2F123&flow=fl-1&state=ignored")));
        QCOMPARE(code.code, QStringLiteral("abc/123"));
        QCOMPARE(code.error, QString());
        QCOMPARE(code.flow, QStringLiteral("fl-1"));
        const kivi::account::OAuthCallback denied = kivi::account::parseOAuthCallback(
            QUrl(QStringLiteral("http://127.0.0.1:51234/callback?error=access_denied")));
        QCOMPARE(denied.code, QString());
        QCOMPARE(denied.error, QStringLiteral("access_denied"));
        QCOMPARE(denied.flow, QString());
        const kivi::account::OAuthCallback plus = kivi::account::parseOAuthCallback(
            QUrl(QStringLiteral("http://127.0.0.1:51234/callback?code=a%2Bb+c")));
        QCOMPARE(plus.code, QStringLiteral("a+b+c"));
    }

    void refreshSendsCurrentTenant_data() {
        QTest::addColumn<QJsonObject>("claims");
        QTest::newRow("org and workspace") << QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-chosen")},
                                                          {QStringLiteral("workspace_id"), QStringLiteral("workspace-chosen")}};
        QTest::newRow("org only") << QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-chosen")}};
        QTest::newRow("no claims") << QJsonObject();
    }

    void refreshSendsCurrentTenant() {
        QFETCH(QJsonObject, claims);
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        sarvam.respond = [](const FakeSarvam::Request &) {
            return FakeSarvam::Response{200, compactJson({{QStringLiteral("token"), QStringLiteral("new")},
                                                           {QStringLiteral("expires_at"), QStringLiteral("2099-01-01T00:00:00Z")}})};
        };
        const QString session = dir.path() + "/session.json";
        QVERIFY(writeExpiredSession(session, claims));
        kivi::account::AuthSession auth(Kivi::kEndpoints, session);
        QVERIFY(auth.signedIn());

        bool done = false;
        auth.bearer(this, [&](bool, const QString &, const QString &) { done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 4000);
        QCOMPARE(sarvam.requests.size(), 1);
        const FakeSarvam::Request &mint = sarvam.requests.first();
        QCOMPARE(mint.method, QByteArray("POST"));
        QCOMPARE(mint.path, QByteArray("/api/v2/auth/jwt"));
        QCOMPARE(bodyOf(mint), claims);
        QCOMPARE(appHeaders(mint), identityHeaders("auth.sarvam.ai", kSessionToken));
    }

    void signInSendsNoTenantAndRefreshKeepsIt() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QJsonObject tenant{{QStringLiteral("org_id"), QStringLiteral("org-default")},
                                 {QStringLiteral("workspace_id"), QStringLiteral("workspace-default")}};
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt") {
                mints.append(bodyOf(request));
                return FakeSarvam::Response{200, compactJson({{QStringLiteral("token"), fakeOrgJwt(tenant)},
                                                               {QStringLiteral("expires_at"), QStringLiteral("2099-01-01T00:00:00Z")}})};
            }
            if (request.path.startsWith("/identity/self-service/login/api"))
                return FakeSarvam::Response{200, compactJson({{QStringLiteral("id"), QStringLiteral("f1")},
                                                               {QStringLiteral("ui"), QJsonObject{{QStringLiteral("action"), QStringLiteral("https://login.sarvam.ai/identity/submit")}}}})};
            if (request.path == "/identity/submit")
                return FakeSarvam::Response{200, compactJson({{QStringLiteral("session_token"), QStringLiteral("session-token")}})};
            return FakeSarvam::Response{200, compactJson({{QStringLiteral("identity"), QJsonObject{{QStringLiteral("id"), QStringLiteral("user-1")}}}})};
        };
        kivi::account::AuthSession auth(Kivi::kEndpoints, dir.path() + "/session.json");
        ReplyWait signedIn;
        auth.signInWithPassword(QStringLiteral("demo@example.com"), QStringLiteral("password"), signedIn.reply());
        QTRY_VERIFY_WITH_TIMEOUT(signedIn.ok, 4000);
        bool refreshed = false;
        auth.refreshBearer(this, [&](bool ok, const QString &, const QString &) { refreshed = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(refreshed, 4000);
        QCOMPARE(mints, (QList<QJsonObject>{QJsonObject(), tenant}));
        for (const FakeSarvam::Request &request : sarvam.requests) {
            if (request.path == "/api/v2/auth/jwt")
                QCOMPARE(appHeaders(request), identityHeaders("auth.sarvam.ai", kSessionToken));
        }
    }

    void refreshRefusedByServer_data() {
        QTest::addColumn<QString>("code");
        QTest::addColumn<int>("refusals");
        QTest::addColumn<int>("withTenant");
        QTest::addColumn<int>("withoutTenant");
        QTest::addColumn<bool>("succeeds");
        QTest::newRow("removed from the org") << "NOT_AN_ORG_MEMBER" << 100 << 3 << 1 << true;
        QTest::newRow("removed from the workspace") << "WORKSPACE_ACCESS_DENIED" << 100 << 1 << 1 << true;
        QTest::newRow("membership not visible yet") << "NOT_AN_ORG_MEMBER" << 1 << 2 << 0 << true;
        QTest::newRow("network not allowed") << "IP_NOT_ALLOWED" << 100 << 1 << 0 << false;
    }

    void refreshRefusedByServer() {
        QFETCH(QString, code);
        QFETCH(int, refusals);
        QFETCH(int, withTenant);
        QFETCH(int, withoutTenant);
        QFETCH(bool, succeeds);
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QJsonObject tenant{{QStringLiteral("org_id"), QStringLiteral("org-chosen")},
                                 {QStringLiteral("workspace_id"), QStringLiteral("workspace-chosen")}};
        const QString session = dir.path() + "/session.json";
        QVERIFY(writeExpiredSession(session, tenant));
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            mints.append(bodyOf(request));
            if (!mints.last().isEmpty() && mints.size() <= refusals)
                return FakeSarvam::Response{403, compactJson({{QStringLiteral("error"), code}})};
            return FakeSarvam::Response{200, compactJson({{QStringLiteral("token"), fakeOrgJwt(mints.last())},
                                                           {QStringLiteral("expires_at"), QStringLiteral("2099-01-01T00:00:00Z")}})};
        };
        kivi::account::AuthSession auth(Kivi::kEndpoints, session, fastMints());
        QVERIFY(auth.signedIn());
        QSignalSpy scopeChanged(&auth, &kivi::account::AuthSession::scopeChanged);
        bool done = false;
        bool ok = false;
        QString error;
        auth.bearer(this, [&](bool result, const QString &, const QString &reason) {
            done = true;
            ok = result;
            error = reason;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QList<QJsonObject> expected(withTenant, tenant);
        expected.append(QList<QJsonObject>(withoutTenant));
        QCOMPARE(mints, expected);
        QCOMPARE(ok, succeeds);
        QVERIFY(auth.signedIn());
        QCOMPARE(auth.scope()->orgId, withoutTenant ? QString() : QStringLiteral("org-chosen"));
        QCOMPARE(auth.scope()->workspaceId, withoutTenant ? QString() : QStringLiteral("workspace-chosen"));
        QCOMPARE(scopeChanged.count(), withoutTenant);
        if (!succeeds)
            QCOMPARE(error, QStringLiteral("Could not start your Kivi session: That email and password don't match."));
        for (const FakeSarvam::Request &request : sarvam.requests)
            QCOMPARE(appHeaders(request), identityHeaders("auth.sarvam.ai", kSessionToken));
    }

    void kiviApiRequestsAndAuthRefresh() {
        FakeJsonServer server;
        const QString base = server.url().toString() + QLatin1Char('/');
        kivi::account::KiviApi api(
            [](QObject *, BearerCallback callback) { callback(true, QStringLiteral("test-token"), QString()); },
            [](QObject *, BearerCallback callback) { callback(true, QStringLiteral("refreshed-token"), QString()); },
            base, 15000);

        bool done = false;
        bool ok = false;
        int status = 0;
        QJsonObject json;
        QString error;
        auto reset = [&] {
            done = false;
            ok = false;
            status = 0;
            json = QJsonObject();
            error.clear();
        };
        auto capture = [&](bool ok_, int status_, const QJsonDocument &document, const Message &error_) {
            done = true;
            ok = ok_;
            status = status_;
            json = document.object();
            error = error_.english();
        };

        server.respond = [](const FakeJsonServer::Request &) {
            return FakeJsonServer::Response{200, QByteArray(R"({"shortcuts":[{"id":"s1","trigger":"my email"}],"active_count":1,"active_limit":25,"has_more":false})")};
        };
        api.send("GET", QStringLiteral("v1/spoken-shortcuts?limit=100"), std::nullopt, this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 200);
        QCOMPARE(json.value(QStringLiteral("shortcuts")).toArray().size(), 1);
        QCOMPARE(json.value(QStringLiteral("active_count")).toInt(), 1);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("GET"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts?limit=100"));
        QCOMPARE(server.requests.at(0).headers.value("authorization"), QByteArray("Bearer test-token"));

        server.requests.clear();
        server.respond = [](const FakeJsonServer::Request &request) {
            if (request.headers.value("authorization") == "Bearer stale")
                return FakeJsonServer::Response{401, QByteArray(R"({"error":"expired"})")};
            return FakeJsonServer::Response{200, QByteArray(R"({"ok":true})")};
        };
        kivi::account::KiviApi retry(
            [](QObject *, BearerCallback callback) { callback(true, QStringLiteral("stale"), QString()); },
            [](QObject *, BearerCallback callback) { callback(true, QStringLiteral("fresh"), QString()); },
            base, 15000);
        reset();
        retry.send("GET", QStringLiteral("v1/ping"), std::nullopt, this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(server.requests.at(0).headers.value("authorization"), QByteArray("Bearer stale"));
        QCOMPARE(server.requests.at(1).headers.value("authorization"), QByteArray("Bearer fresh"));

        server.requests.clear();
        server.respond = [](const FakeJsonServer::Request &request) {
            return FakeJsonServer::Response{request.method == "DELETE" ? 204 : 200,
                                            request.method == "DELETE" ? QByteArray() : QByteArray(R"({"id":"s1"})")};
        };
        reset();
        api.send("POST", QStringLiteral("v1/spoken-shortcuts"),
                 QJsonObject{{QStringLiteral("creation_id"), QStringLiteral("c1")},
                             {QStringLiteral("trigger"), QStringLiteral("my email")},
                             {QStringLiteral("replacement"), QStringLiteral("me@example.com")}},
                 this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 200);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("POST"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts"));
        QCOMPARE(server.requests.at(0).headers.value("content-type"), QByteArray("application/json"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body).object().value(QStringLiteral("creation_id")).toString(),
                 QStringLiteral("c1"));

        server.requests.clear();
        reset();
        api.send("PATCH", QStringLiteral("v1/spoken-shortcuts/s1"),
                 QJsonObject{{QStringLiteral("trigger"), QStringLiteral("work email")}}, this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("PATCH"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts/s1"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body).object().value(QStringLiteral("trigger")).toString(),
                 QStringLiteral("work email"));

        server.requests.clear();
        reset();
        api.send("DELETE", QStringLiteral("v1/spoken-shortcuts/s1"), std::nullopt, this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 204);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("DELETE"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts/s1"));
        QVERIFY(server.requests.at(0).body.isEmpty());

        server.requests.clear();
        reset();
        server.respond = [](const FakeJsonServer::Request &) {
            return FakeJsonServer::Response{400, QByteArray(R"({"error":"triggers max out at 120 characters"})")};
        };
        api.send("GET", QStringLiteral("v1/spoken-shortcuts"), std::nullopt, this, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(!ok);
        QCOMPARE(status, 400);
        QCOMPARE(error, QStringLiteral("triggers max out at 120 characters"));
    }

    void passwordEmailCodeAndLogoutRequests() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        sarvam.respond = fakeKivi;
        const QString session = dir.path() + "/session.json";
        kivi::account::AuthSession auth(Kivi::kEndpoints, session);

        ReplyWait password;
        auth.signInWithPassword(QStringLiteral(" demo@example.com "), QStringLiteral("secret"), password.reply());
        QTRY_VERIFY2_WITH_TIMEOUT(password.ok, qPrintable(password.error.english()), 4000);
        QStringList trace;
        for (const FakeSarvam::Request &request : sarvam.requests)
            trace << QString::fromUtf8(request.method + " " + request.path);
        QCOMPARE(trace, QStringList({QStringLiteral("GET /identity/self-service/login/api"),
                                     QStringLiteral("POST /identity/self-service/login?flow=flow-1"),
                                     QStringLiteral("GET /identity/sessions/whoami"),
                                     QStringLiteral("POST /api/v2/auth/jwt")}));
        QCOMPARE(appHeaders(sarvam.requests.at(0)), identityHeaders("login.sarvam.ai"));
        QVERIFY(sarvam.requests.at(0).body.isEmpty());
        QCOMPARE(appHeaders(sarvam.requests.at(1)), identityHeaders("login.sarvam.ai"));
        QCOMPARE(bodyOf(sarvam.requests.at(1)),
                 QJsonObject({{QStringLiteral("identifier"), QStringLiteral("demo@example.com")},
                              {QStringLiteral("method"), QStringLiteral("password")},
                              {QStringLiteral("password"), QStringLiteral("secret")}}));
        QCOMPARE(appHeaders(sarvam.requests.at(2)), identityHeaders("login.sarvam.ai", kSessionToken));
        QVERIFY(sarvam.requests.at(2).body.isEmpty());
        QCOMPARE(appHeaders(sarvam.requests.at(3)), identityHeaders("auth.sarvam.ai", kSessionToken));
        QCOMPARE(bodyOf(sarvam.requests.at(3)), QJsonObject());
        QCOMPARE(auth.state().email, QStringLiteral("demo@example.com"));
        QCOMPARE(auth.state().name, QStringLiteral("Demo User"));
        QCOMPARE(auth.scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(auth.scope()->orgId, QStringLiteral("org-1"));
        QCOMPARE(auth.scope()->workspaceId, QStringLiteral("workspace-1"));
        const QJsonObject saved = QJsonDocument::fromJson(readFile(session)).object();
        QCOMPARE(saved.value(QStringLiteral("sessionToken")).toString(), QStringLiteral("session-token"));
        QCOMPARE(saved.value(QStringLiteral("orgJwt")).toString(),
                 fakeOrgJwt({{QStringLiteral("org_id"), QStringLiteral("org-1")},
                             {QStringLiteral("workspace_id"), QStringLiteral("workspace-1")}}));
        QCOMPARE(saved.value(QStringLiteral("orgJwtExpires")).toString(), QStringLiteral("2100-01-01T00:00:00.000Z"));
        QCOMPARE(saved.value(QStringLiteral("email")).toString(), QStringLiteral("demo@example.com"));
        QCOMPARE(saved.value(QStringLiteral("name")).toString(), QStringLiteral("Demo User"));
        QCOMPARE(saved.value(QStringLiteral("userId")).toString(), QStringLiteral("user-1"));
        QCOMPARE(saved.value(QStringLiteral("orgId")).toString(), QStringLiteral("org-1"));
        QCOMPARE(saved.value(QStringLiteral("workspaceId")).toString(), QStringLiteral("workspace-1"));
        const QFile::Permissions perms = QFile::permissions(session);
        QVERIFY(perms & QFile::ReadOwner);
        QVERIFY(perms & QFile::WriteOwner);
        QCOMPARE(int(perms & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther
                              | QFile::WriteOther | QFile::ExeOther)),
                 0);

        bool removed = false;
        auth.signOut(this, [&removed](bool gone) { removed = gone; });
        QTRY_COMPARE(sarvam.count("/identity/self-service/logout/api", "DELETE"), 1);
        QVERIFY(!auth.signedIn());
        QVERIFY(!QFile::exists(session));
        QVERIFY(removed);
        const FakeSarvam::Request logout = sarvam.requests.last();
        QCOMPARE(logout.method, QByteArray("DELETE"));
        QCOMPARE(logout.path, QByteArray("/identity/self-service/logout/api"));
        QCOMPARE(bodyOf(logout), (QJsonObject{{QStringLiteral("session_token"), QStringLiteral("session-token")}}));
        QCOMPARE(appHeaders(logout), identityHeaders("login.sarvam.ai"));

        sarvam.requests.clear();
        ReplyWait code;
        auth.requestEmailCode(QStringLiteral(" demo@example.com "), code.reply());
        QTRY_VERIFY_WITH_TIMEOUT(code.ok, 4000);
        QVERIFY(auth.state().otpSent);
        QCOMPARE(auth.state().pendingEmail, QStringLiteral("demo@example.com"));
        QCOMPARE(sarvam.requests.size(), 2);
        QCOMPARE(sarvam.requests.at(0).method, QByteArray("GET"));
        QCOMPARE(sarvam.requests.at(0).path, QByteArray("/identity/self-service/login/api"));
        QCOMPARE(appHeaders(sarvam.requests.at(0)), identityHeaders("login.sarvam.ai"));
        QCOMPARE(sarvam.requests.at(1).method, QByteArray("POST"));
        QCOMPARE(sarvam.requests.at(1).path, QByteArray("/identity/self-service/login?flow=flow-1"));
        QCOMPARE(bodyOf(sarvam.requests.at(1)),
                 QJsonObject({{QStringLiteral("identifier"), QStringLiteral("demo@example.com")},
                              {QStringLiteral("method"), QStringLiteral("code")}}));
        QCOMPARE(appHeaders(sarvam.requests.at(1)), identityHeaders("login.sarvam.ai"));

        sarvam.requests.clear();
        ReplyWait verified;
        auth.submitEmailCode(QStringLiteral("123456"), verified.reply());
        QTRY_VERIFY_WITH_TIMEOUT(verified.ok, 4000);
        QVERIFY(auth.signedIn());
        QVERIFY(!auth.state().otpSent);
        QCOMPARE(sarvam.requests.at(0).method, QByteArray("POST"));
        QCOMPARE(sarvam.requests.at(0).path, QByteArray("/identity/self-service/login?flow=flow-2"));
        QCOMPARE(bodyOf(sarvam.requests.at(0)),
                 QJsonObject({{QStringLiteral("code"), QStringLiteral("123456")},
                              {QStringLiteral("identifier"), QStringLiteral("demo@example.com")},
                              {QStringLiteral("method"), QStringLiteral("code")}}));
        QCOMPARE(appHeaders(sarvam.requests.at(0)), identityHeaders("login.sarvam.ai"));
        QCOMPARE(sarvam.requests.at(1).path, QByteArray("/identity/sessions/whoami"));
        QCOMPARE(appHeaders(sarvam.requests.at(1)), identityHeaders("login.sarvam.ai", kSessionToken));
        QCOMPARE(sarvam.requests.at(2).path, QByteArray("/api/v2/auth/jwt"));
        QCOMPARE(bodyOf(sarvam.requests.at(2)), QJsonObject());
        QCOMPARE(appHeaders(sarvam.requests.at(2)), identityHeaders("auth.sarvam.ai", kSessionToken));
    }

    void lateReplyOfReplacedSignInDoesNotWrite() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response = fakeKivi(request);
            if (request.method == "POST" && bodyOf(request).value(QStringLiteral("password")).toString() == QLatin1String("first")) {
                response.delayMs = 400;
                response.status = 200;
                response.body = compactJson({{QStringLiteral("session_token"), QStringLiteral("token-first")}});
            }
            if (bodyOf(request).value(QStringLiteral("password")).toString() == QLatin1String("second"))
                response.body = compactJson({{QStringLiteral("session_token"), QStringLiteral("token-second")}});
            return response;
        };
        const QString session = dir.path() + "/session.json";
        kivi::account::AuthSession auth(Kivi::kEndpoints, session);
        ReplyWait first;
        auth.signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("first"), first.reply());
        QTRY_VERIFY(sarvam.count("/identity/self-service/login", "POST") == 1);
        ReplyWait second;
        auth.signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("second"), second.reply());
        QTRY_COMPARE(first.count, 1);
        QVERIFY(!first.ok);
        QVERIFY(first.error.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(second.ok, 4000);
        QVERIFY(auth.signedIn());
        QCOMPARE(QJsonDocument::fromJson(readFile(session)).object().value(QStringLiteral("sessionToken")).toString(),
                 QStringLiteral("token-second"));
        const QByteArray saved = readFile(session);
        const int whoami = sarvam.count("/identity/sessions/whoami", "GET");
        QTest::qWait(600);
        QCOMPARE(first.count, 1);
        QCOMPARE(readFile(session), saved);
        QCOMPARE(auth.scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(QJsonDocument::fromJson(readFile(session)).object().value(QStringLiteral("sessionToken")).toString(),
                 QStringLiteral("token-second"));
        QCOMPARE(sarvam.count("/identity/sessions/whoami", "GET"), whoami);
        bool sawFirst = false;
        for (const FakeSarvam::Request &request : sarvam.requests) {
            if (request.headers.value("x-session-token") == "token-first")
                sawFirst = true;
        }
        QVERIFY(!sawFirst);
    }

    void lateReplyOfCancelledSignInDoesNotWrite() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response = fakeKivi(request);
            if (request.method == "POST" && request.path.startsWith("/identity/self-service/login"))
                response.delayMs = 400;
            return response;
        };
        const QString session = dir.path() + "/session.json";
        kivi::account::AuthSession auth(Kivi::kEndpoints, session);
        ReplyWait attempt;
        auth.signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("secret"), attempt.reply());
        QTRY_VERIFY(sarvam.count("/identity/self-service/login", "POST") == 1);
        auth.cancelSignIn();
        QTRY_COMPARE(attempt.count, 1);
        QVERIFY(!attempt.ok);
        QVERIFY(attempt.error.isEmpty());
        QTest::qWait(400);
        QCOMPARE(attempt.count, 1);
        QVERIFY(!auth.signedIn());
        QVERIFY(!QFile::exists(session));
        QCOMPARE(sarvam.count("/identity/sessions/whoami", "GET"), 0);
        QCOMPARE(sarvam.count("/api/v2/auth/jwt", "POST"), 0);
    }

    void lateReplyOfSignedOutSignInDoesNotWrite() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response = fakeKivi(request);
            if (request.method == "POST" && request.path.startsWith("/identity/self-service/login"))
                response.delayMs = 400;
            return response;
        };
        const QString session = dir.path() + "/session.json";
        kivi::account::AuthSession auth(Kivi::kEndpoints, session);
        ReplyWait attempt;
        auth.signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("secret"), attempt.reply());
        QTRY_VERIFY(sarvam.count("/identity/self-service/login", "POST") == 1);
        bool removed = false;
        auth.signOut(this, [&removed](bool gone) { removed = gone; });
        QTRY_COMPARE(attempt.count, 1);
        QVERIFY(!attempt.ok);
        QTest::qWait(400);
        QVERIFY(!auth.signedIn());
        QVERIFY(!QFile::exists(session));
        QVERIFY(removed);
        QCOMPARE(sarvam.count("/identity/sessions/whoami", "GET"), 0);
        QCOMPARE(sarvam.count("/identity/self-service/logout/api", "DELETE"), 0);
    }

    void oldSessionFileLoadsAndStaysSignedIn() {
        AccountRig rig;
        QVERIFY(QDir().mkpath(rig.dataDir()));
        const QString fixture = QStringLiteral(KIVI_TEST_DATA_DIR "/fixtures/old-data/data/session.json");
        const QByteArray original = readFile(fixture);
        QVERIFY(!original.isEmpty());
        QVERIFY(QFile::copy(fixture, rig.sessionFile()));
        QVERIFY(QFile::setPermissions(rig.sessionFile(), QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(rig.start());
        QVERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QCOMPARE(rig.account->signInState().name, QStringLiteral("Demo User"));
        QCOMPARE(rig.account->scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(rig.account->scope()->orgId, QStringLiteral("org-1"));
        QCOMPARE(rig.account->scope()->workspaceId, QStringLiteral("workspace-1"));
        QCOMPARE(readFile(rig.sessionFile()), original);
        QCOMPARE(rig.sarvam.count("/api/v2/auth/jwt", "POST"), 0);

        bool done = false;
        QString bearer;
        rig.account->bearer(rig.account.get(), [&](bool ok, const QString &token, const QString &) {
            done = true;
            bearer = token;
            QVERIFY(ok);
        });
        QTRY_VERIFY(done);
        QCOMPARE(bearer, QStringLiteral("e30.eyJvcmdfaWQiOiJvcmctMSIsIndvcmtzcGFjZV9pZCI6IndvcmtzcGFjZS0xIn0.x"));
        QCOMPARE(rig.sarvam.count("/api/v2/auth/jwt", "POST"), 0);

        rig.restart();
        QVERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QCOMPARE(rig.account->scope()->orgId, QStringLiteral("org-1"));
        QCOMPARE(rig.account->scope()->workspaceId, QStringLiteral("workspace-1"));
        QCOMPARE(readFile(rig.sessionFile()), original);
        QCOMPARE(rig.sarvam.count("/api/v2/auth/jwt", "POST"), 0);
    }

    void keyringMovesTheSessionAndSignOutClearsBoth() {
        AccountRig rig;
        RestoredEnv secrets("KIVI_DISABLE_SECRET_SERVICE");
        ToolBin tools{rig.root() + "/bin", rig.root() + "/secret.log"};
        QVERIFY(installSecretTool(tools, false));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(QDir().mkpath(rig.dataDir()));
        const QByteArray session = compactJson({{QStringLiteral("sessionToken"), QStringLiteral("session-token")},
                                                 {QStringLiteral("orgJwt"), fakeOrgJwt({{QStringLiteral("org_id"), QStringLiteral("org-1")},
                                                                                        {QStringLiteral("workspace_id"), QStringLiteral("workspace-1")}})},
                                                 {QStringLiteral("orgJwtExpires"), QStringLiteral("2100-01-01T00:00:00.000Z")},
                                                 {QStringLiteral("email"), QStringLiteral("demo@example.com")},
                                                 {QStringLiteral("name"), QStringLiteral("Demo User")},
                                                 {QStringLiteral("userId"), QStringLiteral("user-1")},
                                                 {QStringLiteral("orgId"), QStringLiteral("org-1")},
                                                 {QStringLiteral("workspaceId"), QStringLiteral("workspace-1")}});
        QVERIFY(write(rig.sessionFile(), session));
        const QString key = authKey(rig.sessionFile());
        const QString entry = rig.root() + "/keyring/" + key;
        QVERIFY(rig.start());
        QVERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QTRY_VERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(readFile(entry), session);
        const QStringList stored = tools.lines();
        QVERIFY(stored.contains(QStringLiteral("lookup service kivi key ") + key));
        QVERIFY(stored.contains(QStringLiteral("store --label Kivi service kivi key ") + key));

        rig.restart();
        QVERIFY(rig.account->signInState().signedIn);
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(readFile(entry), session);

        const auto signOut = rig.call("sign_out");
        QVERIFY(!rig.account->signInState().signedIn);
        QTRY_COMPARE(signOut->count, 1);
        // The answer comes once the keyring no longer holds the sign-in.
        QVERIFY(!QFile::exists(entry));
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QVERIFY(tools.lines().contains(QStringLiteral("clear service kivi key ") + key));
    }

    void failedKeyringKeepsTheFileSignIn() {
        AccountRig rig;
        RestoredEnv secrets("KIVI_DISABLE_SECRET_SERVICE");
        ToolBin tools{rig.root() + "/bin", rig.root() + "/secret.log"};
        QVERIFY(installSecretTool(tools, true));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(rig.seedSession());
        const QByteArray session = readFile(rig.sessionFile());
        QVERIFY(!session.isEmpty());
        QVERIFY(rig.start());
        QVERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QCOMPARE(readFile(rig.sessionFile()), session);
        QVERIFY(tools.lines().contains(QStringLiteral("lookup service kivi key ") + authKey(rig.sessionFile())));
        QTRY_VERIFY(tools.lines().contains(QStringLiteral("store --label Kivi service kivi key ") + authKey(rig.sessionFile())));

        rig.restart();
        QVERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(readFile(rig.sessionFile()), session);
    }

    void googleSignInSucceeds() {
        AccountRig rig;
        ToolBin tools{rig.root() + "/bin", rig.root() + "/opened"};
        QVERIFY(installOpener(tools));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(rig.start());
        rig.call("google_signin");
        QTRY_VERIFY(rig.account->signInState().oauthPending);
        QTRY_VERIFY(!tools.lines().isEmpty());
        QCOMPARE(tools.lines().first(),
                 QStringLiteral("https://kivi.sarvam.ai/auth/google/start?to=https%3A%2F%2Faccounts.example%2Fo%2Fauthorize%3Fstate%3D1%26prompt%3Dselect_account"));
        const CallbackPage page = callbackPage(51234, QStringLiteral("code=back&flow=fl-1"));
        QVERIFY2(page.status == 200, qPrintable(page.error + " " + QString::fromUtf8(page.body)));
        QVERIFY(page.body.contains("You are signed in."));
        QTRY_VERIFY(rig.account->signInState().signedIn);
        QVERIFY(!rig.account->signInState().busy);
        QVERIFY(!rig.account->signInState().oauthPending);
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QVERIFY(QFile::exists(rig.sessionFile()));

        QStringList trace;
        for (const FakeSarvam::Request &request : rig.sarvam.requests) {
            if (request.path.startsWith("/identity") || request.path.startsWith("/auth/done")
                || request.path == "/api/v2/auth/jwt")
                trace << QString::fromUtf8(request.method + " " + request.path);
        }
        QCOMPARE(trace, QStringList({
            QStringLiteral("GET /auth/done/windows"),
            QStringLiteral("GET /identity/self-service/login/api?return_to=https%3A%2F%2Fkivi.sarvam.ai%2Fauth%2Fdone%2Fwindows&return_session_token_exchange_code=true"),
            QStringLiteral("POST /identity/self-service/login?flow=flow-1"),
            QStringLiteral("GET /identity/sessions/token-exchange?init_code=exchange&return_to_code=back"),
            QStringLiteral("GET /identity/sessions/whoami"),
            QStringLiteral("POST /api/v2/auth/jwt"),
        }));
        QCOMPARE(appHeaders(rig.sarvam.requests.at(0)), identityHeaders("kivi.sarvam.ai"));
        QCOMPARE(appHeaders(rig.sarvam.requests.at(1)), identityHeaders("login.sarvam.ai"));
        QCOMPARE(bodyOf(rig.sarvam.requests.at(2)),
                 QJsonObject({{QStringLiteral("method"), QStringLiteral("oidc")},
                              {QStringLiteral("provider"), QStringLiteral("google")}}));
        QCOMPARE(appHeaders(rig.sarvam.requests.at(2)), identityHeaders("login.sarvam.ai"));
        QCOMPARE(appHeaders(rig.sarvam.requests.at(3)), identityHeaders("login.sarvam.ai"));
        QVERIFY(rig.sarvam.requests.at(3).body.isEmpty());
        QCOMPARE(appHeaders(rig.sarvam.requests.at(4)), identityHeaders("login.sarvam.ai", kSessionToken));
        QCOMPARE(bodyOf(rig.sarvam.requests.at(5)), QJsonObject());
        QCOMPARE(appHeaders(rig.sarvam.requests.at(5)), identityHeaders("auth.sarvam.ai", kSessionToken));
    }

    void googleSignInDecline() {
        AccountRig rig;
        ToolBin tools{rig.root() + "/bin", rig.root() + "/opened"};
        QVERIFY(installOpener(tools));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(rig.start());
        rig.call("google_signin");
        QTRY_VERIFY(!tools.lines().isEmpty());
        const CallbackPage page = callbackPage(51234, QStringLiteral("error=access_denied"));
        QVERIFY2(page.status == 200, qPrintable(page.error + " " + QString::fromUtf8(page.body)));
        QVERIFY(page.body.contains("Head back to Kivi."));
        QTRY_VERIFY(!rig.account->signInState().busy);
        QVERIFY(!rig.account->signInState().signedIn);
        QVERIFY(!rig.account->signInState().oauthPending);
        QVERIFY(rig.notices.current.isEmpty());
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(rig.sarvam.count("/identity/sessions/token-exchange"), 0);
    }

    void googleSignInStaleBrowserSession() {
        AccountRig rig;
        ToolBin tools{rig.root() + "/bin", rig.root() + "/opened"};
        QVERIFY(installOpener(tools));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(rig.start());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/identity/sessions/token-exchange"))
                return FakeSarvam::Response{200, compactJson({{QStringLiteral("session_token"), QStringLiteral("session-token")},
                                                               {QStringLiteral("session"), QJsonObject{{QStringLiteral("authenticated_at"), QStringLiteral("2020-03-01T09:59:50Z")}}}})};
            return fakeKivi(request);
        };
        rig.call("google_signin");
        QTRY_VERIFY(!tools.lines().isEmpty());
        const CallbackPage page = callbackPage(51234, QStringLiteral("code=back"));
        QVERIFY2(page.status == 200, qPrintable(page.error));
        QTRY_COMPARE(rig.notices.current,
                     QStringLiteral("Your browser is already signed in to a Sarvam account, so Kivi couldn't tell which Google account you picked. Sign out at platform.sarvam.ai and try again, or use email and password below."));
        QVERIFY(!rig.account->signInState().signedIn);
        QVERIFY(!rig.account->signInState().busy);
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(rig.sarvam.count("/identity/sessions/whoami", "GET"), 0);
    }

    void googleSignInBusyPort() {
        QTcpServer busy;
        QVERIFY(busy.listen(QHostAddress::LocalHost, 51234));
        AccountRig rig;
        QVERIFY(rig.start());
        rig.call("google_signin");
        QTRY_COMPARE(rig.notices.current,
                     QStringLiteral("Could not start Kivi sign-in: port 51234 is already in use. Close any other Kivi window and try again."));
        QVERIFY(!rig.account->signInState().signedIn);
        QVERIFY(!rig.account->signInState().busy);
        QVERIFY(!rig.account->signInState().oauthPending);
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(rig.sarvam.requests.size(), 0);
    }

    void cancelledGoogleCallbackDoesNotSignIn() {
        AccountRig rig;
        ToolBin tools{rig.root() + "/bin", rig.root() + "/opened"};
        QVERIFY(installOpener(tools));
        ScopedEnv path("PATH", (tools.dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(rig.start());
        rig.call("google_signin");
        QTRY_VERIFY(rig.account->signInState().oauthPending);
        QTRY_VERIFY(!tools.lines().isEmpty());
        rig.call("google_cancel");
        QVERIFY(!rig.account->signInState().oauthPending);
        QVERIFY(!rig.account->signInState().busy);
        const CallbackPage page = callbackPage(51234, QStringLiteral("code=back"));
        QTest::qWait(400);
        QCOMPARE(page.status, 0);
        QVERIFY(page.body.isEmpty());
        QVERIFY(!rig.account->signInState().signedIn);
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QCOMPARE(rig.sarvam.count("/identity/sessions/token-exchange"), 0);
    }
};

QTEST_MAIN(AccountSignInTests)
#include "account_signin_tests.moc"
