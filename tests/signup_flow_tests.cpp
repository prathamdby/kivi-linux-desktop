// Creating an account, verifying it, resetting a password and linking Google,
// driven against a Kratos on 127.0.0.1.

#include <QJsonDocument>
#include <QLocale>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include "account/signup/sign_in_flow.h"

#include "support/fake_kratos.h"

using namespace kivi::account;
using namespace support;

namespace {

const QString kEmail = QStringLiteral("asha@example.com");
const QString kPassword = QStringLiteral("Passw0rdX");

SignInFlowConfig configFor(const QUrl &base) {
    SignInFlowConfig config;
    config.kratosBase = base;
    config.userAgent = "kivi-test";
    config.appVersion = QStringLiteral("9.9.9");
    config.osVersion = QStringLiteral("Test OS");
    return config;
}

void settled(const SignInFlow &flow) {
    QTRY_VERIFY(!flow.busy());
}

// What Kratos puts in a reply when the next thing to do is verify an address.
QJsonArray showVerification(const QString &flowId) {
    const QJsonObject flow{{"id", flowId}, {"verifiable_address", kEmail}};
    return {QJsonObject{{"action", "show_verification_ui"}, {"flow", flow}}};
}

// The login, registration and verification routes of a Kratos that says yes.
void agreeable(FakeKratos &kratos) {
    kratos.on("GET", "self-service/login/api", 200, kratosFlow(kratos.url("login")));
    kratos.on("POST", "login", 200, {{"session_token", "session-login"}});
    kratos.on("GET", "self-service/registration/api", 200, kratosFlow(kratos.url("registration")));
    kratos.on("POST", "registration", 200, {{"session_token", "session-new"}, {"continue_with", showVerification("v-1")}});
    QJsonObject sent = kratosFlow(kratos.url("verify"));
    sent.insert("state", "sent_email");
    kratos.on("GET", "self-service/verification/flows", 200, sent);
    kratos.on("GET", "self-service/verification/api", 200, kratosFlow(kratos.url("verify-again")));
    kratos.on("POST", "verify-again", 200, {{"state", "sent_email"}});
    kratos.on("POST", "verify", 200, {{"state", "passed_challenge"}});
}

// Recovery as the browser flow does it: a cookie and a CSRF token from each step.
void recoverable(FakeKratos &kratos) {
    kratos.on("GET", "self-service/recovery/browser", 200, kratosFlow(kratos.url("recovery"), "csrf-1"),
              {"Set-Cookie: csrf_cookie=one; Path=/"});
    QJsonObject sent = kratosFlow(kratos.url("recovery-code"), "csrf-2");
    sent.insert("state", "sent_email");
    kratos.on("POST", "recovery", 200, sent);
    kratos.on("POST", "recovery-code", 422, {{"redirect_browser_to", kratos.url("self-service/settings/browser?flow=s")}},
              {"Set-Cookie: ory_session=recovered; Path=/"});
    kratos.on("GET", "self-service/settings/browser", 200, kratosFlow(kratos.url("settings"), "csrf-3"));
    kratos.on("POST", "settings", 200, {{"state", "success"}});
}

void toRecoveryCode(SignInFlow &flow) {
    flow.forgotPassword(kEmail);
    QTRY_COMPARE(flow.step(), QStringLiteral("recoveryCode"));
}

void toNewPassword(SignInFlow &flow) {
    toRecoveryCode(flow);
    flow.submitCode(QStringLiteral("123456"));
    QTRY_COMPARE(flow.step(), QStringLiteral("recoveryNewPassword"));
}

void toVerification(SignInFlow &flow) {
    flow.toggleMode();
    flow.submit(QStringLiteral(" Asha "), kEmail, kPassword);
    QTRY_COMPARE(flow.step(), QStringLiteral("verification"));
}

QString mailBody(const SignInFlow &flow) {
    const QString url = flow.supportUrl();
    return QUrl::fromPercentEncoding(url.mid(url.indexOf(QStringLiteral("&body=")) + 6).toLatin1());
}

// Holds the password post so a test can send the body after the deadline.
class HeldLogin : public QObject {
public:
    HeldLogin() {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection())
                take(socket);
        });
    }

    QUrl base() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/identity/").arg(m_server.serverPort())); }

    void release(int status, const QByteArray &body) {
        if (!m_held)
            return;
        const QByteArray raw = "HTTP/1.1 " + QByteArray::number(status)
                               + " Status\r\nContent-Type: application/json\r\nContent-Length: "
                               + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        m_held->write(raw);
        m_held->disconnectFromHost();
        m_held = nullptr;
    }

private:
    void take(QTcpSocket *socket) {
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            const int headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            const int length = contentLength(*buffer, headerEnd);
            if (buffer->size() < headerEnd + 4 + length)
                return;
            if (buffer->startsWith("POST /identity/login ")) {
                m_held = socket;
                return;
            }
            const QByteArray flow = QJsonDocument(kratosFlow(base().toString() + QStringLiteral("login"))).toJson(QJsonDocument::Compact);
            const QByteArray raw = "HTTP/1.1 200 Status\r\nContent-Type: application/json\r\nContent-Length: "
                                   + QByteArray::number(flow.size()) + "\r\nConnection: close\r\n\r\n" + flow;
            socket->write(raw);
            socket->disconnectFromHost();
        });
    }

    static int contentLength(const QByteArray &header, int headerEnd) {
        const QByteArray lines = header.left(headerEnd).toLower();
        const int at = lines.indexOf("content-length:");
        if (at < 0)
            return 0;
        return lines.mid(at + 15, lines.indexOf('\n', at) - at - 15).trimmed().toInt();
    }

    QTcpServer m_server;
    QPointer<QTcpSocket> m_held;
};

} // namespace

class SignupFlowTests : public QObject {
    Q_OBJECT

private slots:
    void asksForEachFieldWithoutCallingAnyone() {
        FakeKratos kratos;
        SignInFlow flow(configFor(kratos.base()));
        flow.submit({}, "  ", kPassword);
        QCOMPARE(flow.message(), QStringLiteral("enter your email"));
        flow.submit({}, kEmail, {});
        QCOMPARE(flow.message(), QStringLiteral("enter your password"));
        flow.toggleMode();
        QVERIFY(flow.message().isEmpty());
        flow.submit("  ", kEmail, kPassword);
        QCOMPARE(flow.message(), QStringLiteral("enter your name"));
        flow.submit("Asha", kEmail, "short");
        QCOMPARE(flow.message(), QStringLiteral("password must be at least 8 characters"));
        flow.submit("Asha", kEmail, "longenough");
        QCOMPARE(flow.message(), QStringLiteral("password must contain at least 1 number"));
        flow.submit("Asha", kEmail, "longenough1");
        QCOMPARE(flow.message(), QStringLiteral("password must contain both lowercase and uppercase letters"));
        flow.forgotPassword("not-an-address");
        QCOMPARE(flow.message(), QStringLiteral("enter your email above, then tap forgot password"));
        QVERIFY(flow.supportUrl().isEmpty());
        QVERIFY(kratos.requests.isEmpty());
    }

    void tracksThePasswordRules() {
        FakeKratos kratos;
        SignInFlow flow(configFor(kratos.base()));
        flow.editPassword("abcdefgh");
        QCOMPARE(flow.requirements().value("length").toBool(), true);
        QCOMPARE(flow.requirements().value("number").toBool(), false);
        QCOMPARE(flow.requirements().value("mixed").toBool(), false);
        flow.editPassword(kPassword);
        QCOMPARE(flow.requirements().value("help").toString(), QStringLiteral("All met"));
    }

    void signsInWithAPasswordAndHandsOverTheSession() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        QSignalSpy done(&flow, &SignInFlow::signedIn);

        flow.submit({}, "  " + kEmail + " ", kPassword);
        QCOMPARE(flow.busyWith(), QStringLiteral("signingIn"));
        QTRY_COMPARE(ready.size(), 1);
        QCOMPARE(ready.first().first().toString(), QStringLiteral("session-login"));
        QVERIFY(flow.busy());

        const FakeKratos::Request &post = kratos.requests.last();
        QCOMPARE(post.body.value("method").toString(), QStringLiteral("password"));
        QCOMPARE(post.body.value("identifier").toString(), kEmail);
        QCOMPARE(post.body.value("password").toString(), kPassword);
        QCOMPARE(post.headers.value("user-agent"), QByteArray("kivi-test"));

        flow.finishSignIn(true);
        QCOMPARE(done.size(), 1);
        QVERIFY(!flow.busy());
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
    }

    void acceptsAnAnswerGivenDuringTheSignal() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        connect(&flow, &SignInFlow::sessionReady, &flow, [&flow] { flow.finishSignIn(true); });
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!flow.busy());
    }

    void explainsWhatStoppedASignIn_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QByteArray>("header");
        QTest::addColumn<QString>("shown");
        QTest::addColumn<QString>("error");
        const auto json = [](const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); };

        QTest::newRow("wrong password")
            << 400 << json(kratosMessage("The provided credentials are invalid", 4000006)) << QByteArray()
            << "That email and password don't match. Check them and try again."
            << "kratos: invalid_credentials (HTTP 400)";
        QTest::newRow("expired flow")
            << 410 << json({{"error", QJsonObject{{"id", "self_service_flow_expired"}, {"reason", "The self-service flow expired"}}}})
            << QByteArray() << "We couldn't complete sign-in. Please try again." << "kratos: generic (HTTP 410)";
        QTest::newRow("rate limit")
            << 429 << QByteArray("{}") << QByteArray("Retry-After: 30")
            << "Too many sign-in attempts. Wait a minute, then try again." << "rate_limited; kratos: generic (HTTP 429)";
        QTest::newRow("region refused")
            << 403 << json({{"error", QJsonObject{{"code", "GEO_BLOCKED"}}}}) << QByteArray()
            << "Kivi sign-in isn't available in your region yet. If you're using a VPN or proxy, turn it off, then try again."
            << "region_unavailable; kratos: generic (HTTP 403)";
        QTest::newRow("security check")
            << 403 << QByteArray("<html></html>") << QByteArray("Content-Type: text/html")
            << "Your network was stopped by a security check. Try a different network."
            << "security_check; kratos: generic (HTTP 403)";
        QTest::newRow("server down")
            << 503 << QByteArray("oops") << QByteArray()
            << "Kivi sign-in is having trouble right now. Please try again in a bit."
            << "service_unavailable; kratos: service_unavailable (HTTP 503)";
    }

    void explainsWhatStoppedASignIn() {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(QByteArray, header);
        QFETCH(QString, shown);
        QFETCH(QString, error);
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("POST", "login", [&](const FakeKratos::Request &) {
            return FakeKratos::Response{status, body, header.isEmpty() ? QList<QByteArray>() : QList<QByteArray>{header}, false};
        });
        SignInFlow flow(configFor(kratos.base()));
        flow.submit({}, kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), shown);
        QCOMPARE(flow.messageKind(), QStringLiteral("error"));
        const QString mail = mailBody(flow);
        QVERIFY2(mail.contains("\nError: " + error + "\n"), qPrintable(mail));
        QVERIFY(mail.contains("\nStep: SignIn\n"));
        QVERIFY(mail.contains("\nAccount email: " + kEmail + "\n"));
        QVERIFY(mail.contains("\nKivi version: 9.9.9\nLinux: Test OS\n"));
        QVERIFY(!mail.contains(kPassword));
    }

    void reportsAServerThatCannotBeReached() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1/identity/").arg(closed.serverPort()));
        closed.close();
        SignInFlow flow(configFor(base));
        flow.submit({}, kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QVERIFY(mailBody(flow).contains("\nError: connection; socket: ConnectionRefused\n"));
    }

    void givesUpAtTheDeadlineAndIgnoresWhatComesLater() {
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("POST", "login", [](const FakeKratos::Request &) { return FakeKratos::Response{200, "{}", {}, true}; });
        SignInFlowConfig config = configFor(kratos.base());
        config.stepTimeoutMs = 300;
        SignInFlow flow(config);
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        flow.submit({}, kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QCOMPARE(ready.size(), 0);
    }

    void createsAnAccountThenVerifiesAndSignsIn() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        toVerification(flow);
        QCOMPARE(flow.sentTo(), kEmail);
        QCOMPARE(flow.resendSeconds(), 30);
        QCOMPARE(ready.size(), 0);
        for (const FakeKratos::Request &request : std::as_const(kratos.requests)) {
            if (request.path != "/identity/registration")
                continue;
            QCOMPARE(request.body.value("method").toString(), QStringLiteral("password"));
            QCOMPARE(request.body.value("traits").toObject().value("email").toString(), kEmail);
            QCOMPARE(request.body.value("traits").toObject().value("name").toString(), QStringLiteral("Asha"));
        }
        QCOMPARE(kratos.count("POST", "registration"), 1);
        QCOMPARE(kratos.count("GET", "self-service/verification/api"), 0);

        flow.submitCode("12345");
        QCOMPARE(flow.message(), QStringLiteral("enter the 6-digit code"));
        flow.submitCode("123456");
        QTRY_COMPARE(ready.size(), 1);
        QCOMPARE(ready.first().first().toString(), QStringLiteral("session-login"));
        QCOMPARE(kratos.count("POST", "verify"), 1);

        flow.finishSignIn(false);
        QCOMPARE(flow.message(), QStringLiteral("Your email is verified, but we couldn't finish signing you in. Please sign in again."));
    }

    void rejectsWrongAndExpiredVerificationCodes_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("shown");
        QTest::newRow("wrong") << 400 << "That code didn't work. Use the code from the most recent email, or tap resend code.";
        QTest::newRow("expired") << 410 << "That code has expired. Tap resend code to get a new one.";
        QTest::newRow("not passed") << 200 << "That code didn't work. Use the code from the most recent email, or tap resend code.";
        QTest::newRow("server error") << 500 << "Kivi sign-in is having trouble right now. Please try again in a bit.";
    }

    void rejectsWrongAndExpiredVerificationCodes() {
        QFETCH(int, status);
        QFETCH(QString, shown);
        FakeKratos kratos;
        agreeable(kratos);
        QJsonObject still = kratosMessage("The verification code is invalid", 4070006);
        still.insert("state", "sent_email");
        kratos.on("POST", "verify", status, still);
        SignInFlow flow(configFor(kratos.base()));
        toVerification(flow);
        flow.submitCode("000000");
        settled(flow);
        QCOMPARE(flow.message(), shown);
        QCOMPARE(flow.step(), QStringLiteral("verification"));
        QVERIFY(mailBody(flow).contains("\nStep: Verification\n"));
    }

    void resendsAVerificationCodeAfterTheCooldown() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlowConfig config = configFor(kratos.base());
        config.resendCooldownMs = 200;
        SignInFlow flow(config);
        toVerification(flow);
        flow.resend();
        QVERIFY(!flow.busy());
        QCOMPARE(kratos.count("GET", "self-service/verification/api"), 0);
        QTRY_COMPARE(flow.resendSeconds(), 0);
        flow.resend();
        QTRY_COMPARE(flow.message(), QStringLiteral("code resent"));
        QCOMPARE(flow.messageKind(), QStringLiteral("status"));
        QVERIFY(flow.resendSeconds() > 0);
        QCOMPARE(kratos.requests.last().body.value("email").toString(), kEmail);

        QTRY_COMPARE(flow.resendSeconds(), 0);
        kratos.on("POST", "verify-again", 400, kratosMessage("no"));
        flow.resend();
        settled(flow);
        QCOMPARE(flow.message(), QStringLiteral("We couldn't send a new verification code. Please try again."));
    }

    void verifiesAnExistingAccountThatNeverDid() {
        FakeKratos kratos;
        agreeable(kratos);
        const QJsonObject error{{"id", "session_verified_address_required"},
                                {"reason", "Email not verified"},
                                {"details", QJsonObject{{"continue_with", showVerification("v-9")}}}};
        kratos.on("POST", "login", 403, {{"error", error}});
        QJsonObject untouched = kratosFlow(kratos.url("verify"));
        untouched.insert("state", "choose_method");
        kratos.on("GET", "self-service/verification/flows", 200, untouched);
        SignInFlow flow(configFor(kratos.base()));
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(flow.step(), QStringLiteral("verification"));
        QCOMPARE(kratos.count("POST", "verify-again"), 1);
    }

    void pointsAnExistingAccountAtSignIn() {
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("POST", "registration", 400,
                  kratosMessage("An account with the same identifier (email, phone, username, ...) exists already.", 4000007));
        SignInFlow flow(configFor(kratos.base()));
        flow.toggleMode();
        flow.submit("Asha", kEmail, kPassword);
        settled(flow);
        QVERIFY(!flow.creating());
        QCOMPARE(flow.messageKind(), QStringLiteral("notice"));
        QCOMPARE(flow.message(), QStringLiteral("you already have an account with this email — press sign in below. if it isn't verified yet, we'll email you a code."));
        QVERIFY(flow.supportUrl().isEmpty());
    }

    void explainsARefusedNewAccount_data() {
        QTest::addColumn<int>("id");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("shown");
        QTest::newRow("breached") << 4000034 << "The password has been found in data breaches"
                                  << "This password has appeared in a known data breach. Please choose a different password.";
        QTest::newRow("too similar") << 4000031 << "too similar to the identifier"
                                     << "This password is too close to your email address. Please choose one that doesn't contain your email name.";
        QTest::newRow("alias") << 1003 << "no aliases"
                               << "Email addresses with a '+' can't be used. Please sign up with your main email address.";
        QTest::newRow("company") << 1002 << "use sso" << "This looks like a company email. Please use Continue with Google instead.";
        QTest::newRow("other") << 4000002 << "Property is missing" << "Couldn’t create your account. Please try again.";
    }

    void explainsARefusedNewAccount() {
        QFETCH(int, id);
        QFETCH(QString, text);
        QFETCH(QString, shown);
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("POST", "registration", 400, kratosMessage(text, id));
        SignInFlow flow(configFor(kratos.base()));
        flow.toggleMode();
        flow.submit("Asha", kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), shown);
        QVERIFY(flow.creating());
    }

    void resetsAPasswordOverOneCookieSession() {
        FakeKratos kratos;
        recoverable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        toRecoveryCode(flow);
        QCOMPARE(flow.sentTo(), kEmail);
        QCOMPARE(flow.resendSeconds(), 30);
        QCOMPARE(kratos.requests.last().body.value("csrf_token").toString(), QStringLiteral("csrf-1"));
        QVERIFY(kratos.requests.last().headers.value("cookie").contains("csrf_cookie=one"));

        flow.submitCode("123456");
        QTRY_COMPARE(flow.step(), QStringLiteral("recoveryNewPassword"));
        QCOMPARE(kratos.requests.last().body.value("csrf_token").toString(), QStringLiteral("csrf-2"));

        flow.submitNewPassword("short", "short");
        QCOMPARE(flow.message(), QStringLiteral("password must be at least 8 characters"));
        flow.submitNewPassword(kPassword, kPassword + "x");
        QCOMPARE(flow.message(), QStringLiteral("passwords do not match"));
        flow.submitNewPassword(kPassword, kPassword);
        QTRY_COMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.message(), QStringLiteral("password updated — sign in with your new password"));
        const FakeKratos::Request &saved = kratos.requests.last();
        QCOMPARE(saved.body.value("password").toString(), kPassword);
        QCOMPARE(saved.body.value("csrf_token").toString(), QStringLiteral("csrf-3"));
        QVERIFY(saved.headers.value("cookie").contains("ory_session=recovered"));
    }

    void rejectsWrongAndExpiredRecoveryCodes_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("shown");
        QTest::newRow("wrong") << 200 << "That code didn't work. Use the code from the most recent email, or tap resend code.";
        QTest::newRow("expired") << 410 << "That code has expired. Tap resend code to get a new one.";
        QTest::newRow("rate limit") << 429 << "Too many sign-in attempts. Wait a minute, then try again.";
    }

    void rejectsWrongAndExpiredRecoveryCodes() {
        QFETCH(int, status);
        QFETCH(QString, shown);
        FakeKratos kratos;
        recoverable(kratos);
        QJsonObject wrong = kratosMessage("The recovery code is invalid or has already been used.", 4060006);
        wrong.insert("state", "sent_email");
        kratos.on("POST", "recovery-code", status, wrong);
        SignInFlow flow(configFor(kratos.base()));
        toRecoveryCode(flow);
        flow.submitCode("000000");
        settled(flow);
        QCOMPARE(flow.message(), shown);
        QCOMPARE(flow.step(), QStringLiteral("recoveryCode"));
        QVERIFY(mailBody(flow).contains("\nStep: RecoveryCode\n"));
    }

    void staysPutWhenTheResetMailCannotBeSent() {
        FakeKratos kratos;
        recoverable(kratos);
        kratos.on("POST", "recovery", 400, kratosMessage("nope"));
        SignInFlow flow(configFor(kratos.base()));
        flow.forgotPassword(kEmail);
        QCOMPARE(flow.busyWith(), QStringLiteral("sendingReset"));
        settled(flow);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.message(), QStringLiteral("We couldn't send a password reset code. Please try again."));
    }

    void offersAFreshResetAfterAConflict() {
        FakeKratos kratos;
        recoverable(kratos);
        kratos.on("POST", "settings", 409, {{"error", QJsonObject{{"reason", "insert or update violates a resource"}}}});
        SignInFlow flow(configFor(kratos.base()));
        toNewPassword(flow);
        flow.submitNewPassword(kPassword, kPassword);
        settled(flow);
        QVERIFY(flow.resetConflict());
        QCOMPARE(flow.message(), QStringLiteral("Couldn't update your password — this can happen if the reset link was already used. Request a fresh reset email and try again."));
        flow.submitNewPassword({}, {});
        QTRY_COMPARE(flow.step(), QStringLiteral("recoveryCode"));
        QVERIFY(!flow.resetConflict());
        QCOMPARE(kratos.count("POST", "recovery"), 2);
    }

    void explainsARefusedNewPassword() {
        FakeKratos kratos;
        recoverable(kratos);
        kratos.on("POST", "settings", 400, kratosMessage("found in a data breach", 4000034));
        SignInFlow flow(configFor(kratos.base()));
        toNewPassword(flow);
        flow.submitNewPassword(kPassword, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), QStringLiteral("This password has appeared in a known data breach. Please choose a different password."));
        QCOMPARE(flow.step(), QStringLiteral("recoveryNewPassword"));
    }

    void linksGoogleToAPasswordAccount() {
        FakeKratos kratos;
        agreeable(kratos);
        QJsonObject linking = kratosFlow(kratos.url("link"), "csrf-link");
        QJsonObject ui = linking.value("ui").toObject();
        QJsonArray nodes = ui.value("nodes").toArray();
        nodes.append(QJsonObject{{"attributes", QJsonObject{{"name", "identifier"}, {"type", "text"}, {"value", "Asha@Example.com"}}}});
        nodes.append(QJsonObject{{"attributes", QJsonObject{{"name", "provider"}, {"type", "hidden"}, {"value", "google"}}}});
        ui.insert("nodes", nodes);
        linking.insert("ui", ui);
        kratos.on("GET", "self-service/login/flows", 200, linking);
        kratos.on("POST", "link", 200, {{"continue_with", QJsonArray{QJsonObject{
                      {"action", "set_ory_session_token"}, {"ory_session_token", QJsonObject{{"value", "session-linked"}}}}}}});
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy asked(&flow, &SignInFlow::googleRequested);
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);

        flow.requestGoogle();
        QCOMPARE(asked.size(), 1);
        QCOMPARE(flow.googleState(), QStringLiteral("opening"));
        flow.requireGoogleLinking("f-7");
        QTRY_COMPARE(flow.step(), QStringLiteral("linking"));
        QCOMPARE(kratos.requests.last().query, QByteArray("id=f-7"));
        QCOMPARE(flow.linkingEmail(), QStringLiteral("asha@example.com"));
        QCOMPARE(flow.googleState(), QStringLiteral("idle"));

        flow.link(" ", kPassword);
        QCOMPARE(flow.message(), QStringLiteral("enter the email of your existing account"));
        flow.link(kEmail, {});
        QCOMPARE(flow.message(), QStringLiteral("Enter your password."));
        flow.link(kEmail, kPassword);
        QTRY_COMPARE(ready.size(), 1);
        QCOMPARE(ready.first().first().toString(), QStringLiteral("session-linked"));
        const FakeKratos::Request &post = kratos.requests.last();
        QCOMPARE(post.body.value("identifier").toString(), kEmail);
        QCOMPARE(post.body.value("csrf_token").toString(), QStringLiteral("csrf-link"));
        QCOMPARE(post.body.value("provider").toString(), QStringLiteral("google"));
        flow.finishSignIn(false);
        QCOMPARE(flow.message(), QStringLiteral("We couldn't link your Google account. Please try again."));
    }

    void asksToStartAgainWhenTheLinkingFlowIsGone() {
        FakeKratos kratos;
        kratos.on("GET", "self-service/login/flows", 410, {{"error", QJsonObject{{"reason", "expired"}}}});
        SignInFlow flow(configFor(kratos.base()));
        flow.requestGoogle();
        flow.requireGoogleLinking("gone");
        QTRY_COMPARE(flow.step(), QStringLiteral("linking"));
        flow.link(kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.message(), QStringLiteral("Start Google sign-in again to link your account."));
    }

    void setsAPasswordAndLinksInOneGo() {
        FakeKratos kratos;
        recoverable(kratos);
        kratos.on("GET", "self-service/login/flows", 200, kratosFlow(kratos.url("link")));
        kratos.on("POST", "link", 200, {{"session_token", "session-linked"}});
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        flow.requestGoogle();
        flow.requireGoogleLinking("f-7");
        QTRY_COMPARE(flow.step(), QStringLiteral("linking"));
        flow.forgotLinkingPassword({});
        QCOMPARE(flow.message(), QStringLiteral("enter your email first, then reset the password"));
        flow.forgotLinkingPassword(kEmail);
        QTRY_COMPARE(flow.step(), QStringLiteral("recoveryCode"));
        QVERIFY(flow.forLinking());
        flow.submitCode("123456");
        QTRY_COMPARE(flow.step(), QStringLiteral("recoveryNewPassword"));
        flow.submitNewPassword(kPassword, kPassword);
        QTRY_COMPARE(ready.size(), 1);
        QCOMPARE(ready.first().first().toString(), QStringLiteral("session-linked"));
    }

    void offersGoogleAgainWhileTheBrowserIsOpen() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlowConfig config = configFor(kratos.base());
        config.googleRetryMs = 50;
        SignInFlow flow(config);
        QSignalSpy asked(&flow, &SignInFlow::googleRequested);
        QSignalSpy cancelled(&flow, &SignInFlow::googleCancelRequested);
        flow.requestGoogle();
        flow.requestGoogle();
        QCOMPARE(asked.size(), 1);
        QTRY_COMPARE(flow.googleState(), QStringLiteral("stillOpen"));
        flow.requestGoogle();
        QCOMPARE(cancelled.size(), 1);
        QCOMPARE(asked.size(), 2);
        flow.submit({}, kEmail, kPassword);
        QCOMPARE(cancelled.size(), 2);
        QCOMPARE(flow.googleState(), QStringLiteral("idle"));
    }

    void showsWhatGoogleCameBackWith() {
        FakeKratos kratos;
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        flow.requestGoogle();
        flow.finishSignIn(false);
        QVERIFY(flow.message().isEmpty());
        QCOMPARE(flow.googleState(), QStringLiteral("idle"));
        flow.requestGoogle();
        flow.finishSignIn(false, "from the caller");
        QCOMPARE(flow.message(), QStringLiteral("from the caller"));
        flow.requestGoogle();
        flow.finishSignIn(true);
        QCOMPARE(done.size(), 1);
    }

    void leavesTheEmailCodeToTheCaller() {
        FakeKratos kratos;
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy send(&flow, &SignInFlow::emailCodeRequested);
        QSignalSpy check(&flow, &SignInFlow::emailCodeSubmitted);
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        flow.toggleEmailCode();
        flow.submit({}, kEmail, {});
        QCOMPARE(send.size(), 1);
        QCOMPARE(send.first().first().toString(), kEmail);
        flow.emailCodeSent(false, "no such account");
        QCOMPARE(flow.message(), QStringLiteral("no such account"));
        flow.submit({}, kEmail, {});
        flow.emailCodeSent(true);
        QCOMPARE(flow.step(), QStringLiteral("emailCode"));
        QCOMPARE(flow.sentTo(), kEmail);
        flow.submitCode("123456");
        QCOMPARE(check.first().first().toString(), QStringLiteral("123456"));
        flow.finishSignIn(true);
        QCOMPARE(done.size(), 1);
        QVERIFY(kratos.requests.isEmpty());
    }

    void asksForVerificationWhenTheAccountRefusesAnUnverifiedEmail() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(ready.size(), 1);
        flow.finishSignIn(false, {}, "EMAIL_NOT_VERIFIED");
        QTRY_COMPARE(flow.step(), QStringLiteral("verification"));
        QCOMPARE(kratos.count("POST", "verify-again"), 1);

        flow.back();
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(ready.size(), 2);
        flow.finishSignIn(false, {}, "IP_NOT_ALLOWED");
        QCOMPARE(flow.message(), QStringLiteral("Your organization doesn't allow Kivi on this network. Try a different network, or ask your admin."));
    }

    void staysOnSignInWhenTheDeadlineCutsOffVerification() {
        FakeKratos kratos;
        agreeable(kratos);
        const QJsonObject error{{"id", "session_verified_address_required"},
                                {"reason", "Email not verified"},
                                {"details", QJsonObject{{"continue_with", showVerification("v-late")}}}};
        kratos.on("POST", "login", 403, {{"error", error}});
        kratos.on("GET", "self-service/verification/flows", [](const FakeKratos::Request &) {
            return FakeKratos::Response{200, "{}", {}, true};
        });
        SignInFlowConfig config = configFor(kratos.base());
        config.stepTimeoutMs = 300;
        SignInFlow flow(config);
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        flow.submit({}, kEmail, kPassword);
        settled(flow);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.message(), QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QVERIFY(!flow.verificationOpen());
        const int posts = kratos.count("POST", "self-service/verification");
        flow.submitCode(QStringLiteral("123456"));
        QCOMPARE(kratos.count("POST", "self-service/verification"), posts);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(ready.size(), 0);

        HeldLogin late;
        SignInFlowConfig lateConfig = configFor(late.base());
        lateConfig.stepTimeoutMs = 300;
        SignInFlow second(lateConfig);
        second.submit({}, kEmail, kPassword);
        settled(second);
        QCOMPARE(second.step(), QStringLiteral("signIn"));
        QCOMPARE(second.message(), QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QSignalSpy moved(&second, &SignInFlow::changed);
        late.release(403, QJsonDocument(QJsonObject{{"error", error}}).toJson(QJsonDocument::Compact));
        moved.wait(200);
        QCOMPARE(second.step(), QStringLiteral("signIn"));
        QCOMPARE(second.message(), QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QVERIFY(!second.verificationOpen());
    }

    void dropsAStaleGoogleSuccessDuringPasswordHandoff() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy asked(&flow, &SignInFlow::googleRequested);
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        flow.requestGoogle();
        QCOMPARE(asked.size(), 1);
        QObject *attempt = asked.first().first().value<QObject *>();
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(ready.size(), 1);
        flow.finishSignIn(true, {}, {}, attempt);
        QCOMPARE(done.size(), 0);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QVERIFY(flow.busy());
        flow.finishSignIn(true);
        QCOMPARE(done.size(), 1);
    }

    void ignoresASuccessFromACancelledGoogleAttempt() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlowConfig config = configFor(kratos.base());
        config.googleRetryMs = 40;
        SignInFlow flow(config);
        QSignalSpy asked(&flow, &SignInFlow::googleRequested);
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        flow.requestGoogle();
        QTRY_COMPARE(flow.googleState(), QStringLiteral("stillOpen"));
        flow.requestGoogle();
        QCOMPARE(flow.googleState(), QStringLiteral("opening"));
        QCOMPARE(asked.size(), 2);
        flow.finishSignIn(true);
        QCOMPARE(done.size(), 0);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.googleState(), QStringLiteral("opening"));
        flow.requireGoogleLinking("f-7");
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.googleState(), QStringLiteral("opening"));
        flow.requireGoogleLinking("f-7", asked.at(1).first().value<QObject *>());
        QTRY_COMPARE(flow.step(), QStringLiteral("linking"));
    }

    void ignoresAGoogleSuccessAfterEmailCodeStarts() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy asked(&flow, &SignInFlow::googleRequested);
        QSignalSpy done(&flow, &SignInFlow::signedIn);
        flow.requestGoogle();
        QCOMPARE(asked.size(), 1);
        QObject *attempt = asked.first().first().value<QObject *>();

        flow.toggleEmailCode();
        flow.submit({}, kEmail, {});
        QCOMPARE(flow.busyWith(), QStringLiteral("sendingCode"));
        flow.finishSignIn(true, {}, {}, attempt);
        QCOMPARE(done.size(), 0);
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QCOMPARE(flow.busyWith(), QStringLiteral("sendingCode"));
        flow.finishSignIn(true);
        QCOMPARE(done.size(), 0);
        QCOMPARE(flow.busyWith(), QStringLiteral("sendingCode"));
        flow.emailCodeSent(true);
        QCOMPARE(flow.step(), QStringLiteral("emailCode"));
        QCOMPARE(done.size(), 0);
    }

    void signInDoesNotKeepCookies() {
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("GET", "self-service/login/api", 200, kratosFlow(kratos.url("login")),
                  {"Set-Cookie: sid=secret; Path=/"});
        SignInFlow flow(configFor(kratos.base()));
        QSignalSpy ready(&flow, &SignInFlow::sessionReady);
        flow.submit({}, kEmail, kPassword);
        QTRY_COMPARE(ready.size(), 1);
        bool sawPost = false;
        for (const FakeKratos::Request &request : std::as_const(kratos.requests)) {
            if (request.method != "POST")
                continue;
            sawPost = true;
            QVERIFY(!request.headers.contains("cookie"));
        }
        QVERIFY(sawPost);
    }

    void foldsErrorsAndEmailsWithoutTheLocale() {
        struct RestoreLocale {
            QLocale previous = QLocale();
            ~RestoreLocale() { QLocale::setDefault(previous); }
        } restore;
        QLocale::setDefault(QLocale(QLocale::Turkish, QLocale::Turkey));
        FakeKratos kratos;
        agreeable(kratos);
        kratos.on("POST", "registration", 400, {{"error", QJsonObject{{"reason", "EXISTS ALREADY"}}}});
        SignInFlow flow(configFor(kratos.base()));
        flow.toggleMode();
        flow.submit("Asha", kEmail, kPassword);
        settled(flow);
        const QString existing = flow.message();
        QJsonObject linking = kratosFlow(kratos.url("link"), "csrf-link");
        QJsonObject ui = linking.value("ui").toObject();
        QJsonArray nodes = ui.value("nodes").toArray();
        nodes.append(QJsonObject{{"attributes", QJsonObject{{"name", "identifier"}, {"type", "text"}, {"value", "NICK@EXAMPLE.COM"}}}});
        ui.insert("nodes", nodes);
        linking.insert("ui", ui);
        kratos.on("GET", "self-service/login/flows", 200, linking);
        flow.requestGoogle();
        flow.requireGoogleLinking("f-7");
        QTRY_COMPARE(flow.step(), QStringLiteral("linking"));
        const QString folded = flow.linkingEmail();
        QCOMPARE(existing, QStringLiteral("you already have an account with this email — press sign in below. if it isn't verified yet, we'll email you a code."));
        QCOMPARE(folded, QStringLiteral("nick@example.com"));
    }

    void goesBackToACleanSignIn() {
        FakeKratos kratos;
        agreeable(kratos);
        SignInFlow flow(configFor(kratos.base()));
        toVerification(flow);
        const int entry = flow.entry();
        flow.back();
        QCOMPARE(flow.step(), QStringLiteral("signIn"));
        QVERIFY(!flow.creating());
        QVERIFY(flow.message().isEmpty());
        QVERIFY(flow.entry() > entry);
        flow.submitCode("123456");
        QCOMPARE(kratos.count("POST", "verify"), 0);
    }
};

QTEST_GUILESS_MAIN(SignupFlowTests)
#include "signup_flow_tests.moc"
