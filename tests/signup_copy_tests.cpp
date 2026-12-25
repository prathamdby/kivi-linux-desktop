// Copy, rules and error classification for creating an account and resetting a password.

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrl>

#include "account/signup/code_box.h"
#include "account/signup/cooldown.h"
#include "account/signup/errors.h"
#include "account/signup/password_rules.h"
#include "account/signup/support_mail.h"

using namespace kivi::account;

namespace {

HttpReply replyWith(int status, const QByteArray &body, const QMap<QByteArray, QByteArray> &headers = {}) {
    HttpReply reply;
    reply.status = status;
    reply.body = body;
    reply.headers = headers;
    reply.host = QStringLiteral("127.0.0.1");
    reply.path = QStringLiteral("/identity/self-service/registration");
    return reply;
}

QByteArray compact(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

class SignupCopyTests : public QObject {
    Q_OBJECT

private slots:
    void passwordRules() {
        using Problem = PasswordRules::Problem;
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Aa1aaaa")).problem(), Problem::TooShort);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Aa1aaaaa")).problem(), Problem::None);
        QVERIFY(PasswordRules::evaluate(QStringLiteral("Aa1aaaaa")).valid());

        const QChar combining(0x0301);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Aa1aaaa") + combining).problem(), Problem::TooShort);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Aa1aaaaa") + combining).problem(), Problem::None);

        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Abcdefgh")).problem(), Problem::NoNumber);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Abcdefg\u0664")).problem(), Problem::None);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("Abcdefg\u0968")).problem(), Problem::None);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("abcdefg1")).problem(), Problem::NoMixedCase);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("ABCDEFG1")).problem(), Problem::NoMixedCase);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("abc1")).problem(), Problem::TooShort);
        QCOMPARE(PasswordRules::evaluate(QStringLiteral("abcdefgh")).problem(), Problem::NoNumber);
        QCOMPARE(PasswordRules::evaluate(QString()).problem(), Problem::TooShort);
        QVERIFY(!PasswordRules::evaluate(QString()).valid());
    }

    void codeBoxRules() {
        QCOMPARE(sanitizeCode(QStringLiteral("12ab\u0663" "4\u0968" "6xyz")), QStringLiteral("12\u0663" "4\u0968" "6"));
        QCOMPARE(sanitizeCode(QStringLiteral("1234567")), QStringLiteral("123456"));
        QCOMPARE(sanitizeCode(QStringLiteral("abc")), QString());
        const QString supplementary = QString::fromUcs4(U"\U0001D7D9", 1);
        QCOMPARE(sanitizeCode(QStringLiteral("1") + supplementary + QStringLiteral("2")),
                 QStringLiteral("1") + supplementary + QStringLiteral("2"));
        QVERIFY(codeIsComplete(QStringLiteral("123456")));
        QVERIFY(codeIsComplete(QStringLiteral("\u0661\u0662\u0663\u0664\u0665\u0666")));
        QVERIFY(!codeIsComplete(QStringLiteral("12345")));
        QVERIFY(!codeIsComplete(QStringLiteral("12345a")));
        QVERIFY(!codeIsComplete(QStringLiteral("1234567")));
        QVERIFY(!codeIsComplete(QString()));
        QVERIFY(!codeIsComplete(QStringLiteral("123 456")));
        const QString sixWithSupplementary = supplementary + QStringLiteral("12345");
        QVERIFY(codeIsComplete(sixWithSupplementary));
    }

    void kratosErrorObject_data() {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("fallback");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("email");
        QTest::addColumn<QString>("flowId");

        const auto kind = [](FailureKind value) { return static_cast<int>(value); };
        QTest::newRow("verification flow")
            << compact(QJsonObject{{"error", QJsonObject{{"id", "session_verified_address_required"},
                                                         {"reason", "Account not verified"},
                                                         {"details", QJsonObject{{"continue_with", QJsonArray{QJsonObject{
                                                                      {"action", "show_verification_ui"},
                                                                      {"flow", QJsonObject{{"id", "fl-1"}, {"verifiable_address", "a@b.co"}}}}}}}}}}})
            << 400 << "default" << kind(FailureKind::EmailVerificationRequired) << "Account not verified"
            << "a@b.co" << "fl-1";
        QTest::newRow("verified message")
            << compact(QJsonObject{{"error", QJsonObject{{"message", "The email is verified"}}}})
            << 400 << "default" << kind(FailureKind::EmailVerificationRequired) << "The email is verified" << "" << "";
        QTest::newRow("duplicate already exists")
            << compact(QJsonObject{{"error", QJsonObject{{"reason", "An account with this email already exists"}}}})
            << 400 << "default" << kind(FailureKind::SettingsConflict) << "An account with this email already exists"
            << "" << "";
        QTest::newRow("duplicate exists already")
            << compact(QJsonObject{{"error", QJsonObject{{"reason", "Identity exists already"}}}})
            << 400 << "default" << kind(FailureKind::SettingsConflict) << "Identity exists already" << "" << "";
        QTest::newRow("duplicate insert or update")
            << compact(QJsonObject{{"error", QJsonObject{{"reason", "insert or update violated resource constraint"}}}})
            << 409 << "default" << kind(FailureKind::SettingsConflict)
            << "insert or update violated resource constraint" << "" << "";
        QTest::newRow("unknown error object")
            << compact(QJsonObject{{"error", QJsonObject{{"reason", "Something else"}}}})
            << 400 << "default" << kind(FailureKind::Generic) << "Something else" << "" << "";
        QTest::newRow("verified bare")
            << compact(QJsonObject{{"error", QJsonObject{{"message", "account is verified"}}}})
            << 400 << "default" << kind(FailureKind::EmailVerificationRequired) << "account is verified" << "" << "";
    }

    void kratosErrorObject() {
        QFETCH(QByteArray, body);
        QFETCH(int, status);
        QFETCH(QString, fallback);
        QFETCH(int, kind);
        QFETCH(QString, message);
        QFETCH(QString, email);
        QFETCH(QString, flowId);
        const ParsedError parsed = parseKratosError(replyWith(status, body), fallback);
        QCOMPARE(static_cast<int>(parsed.kind), kind);
        QCOMPARE(parsed.message, message);
        QCOMPARE(parsed.email, email);
        QCOMPARE(parsed.flowId, flowId);
    }

    void kratosUiMessages() {
        const auto uiBody = [](const QJsonObject &ui) {
            return compact(QJsonObject{{"ui", ui}});
        };
        QJsonObject ui{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"id", 4000034}, {"text", "Password is in a data breach"}}}}};
        ParsedError parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::PasswordRejected);
        QCOMPARE(parsed.message, QStringLiteral("Password is in a data breach"));

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"text", "Found in a data breach"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::PasswordRejected);

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"id", 4000031}, {"text", "too similar"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::PasswordTooSimilar);

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"text", "Password is too similar to the identifier"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::PasswordTooSimilar);

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"id", 1003}, {"text", "alias"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::EmailAliasRejected);

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"id", 1002}, {"text", "company"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::CompanyEmailRequiresSso);

        ui = QJsonObject{
            {"messages", QJsonArray{QJsonObject{{"type", "error"}, {"text", "First problem"}},
                                    QJsonObject{{"type", "info"}, {"text", "ignore me"}}}},
            {"nodes", QJsonArray{QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"text", "Second problem"}}}}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::InvalidCredentials);
        QCOMPARE(parsed.message, QStringLiteral("First problem. Second problem"));

        ui = QJsonObject{{"messages", QJsonArray{QJsonObject{{"type", "error"}, {"text", "Identity already exists"}}}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::SettingsConflict);

        ui = QJsonObject{{"messages", QJsonArray{}}};
        parsed = parseKratosError(replyWith(400, uiBody(ui)), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::InvalidCredentials);
        QCOMPARE(parsed.message, QStringLiteral("The provided credentials are invalid. Please check your email and password."));

        parsed = parseKratosError(replyWith(503, QByteArrayLiteral("plain")), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::ServiceUnavailable);
        QCOMPARE(parsed.message, QStringLiteral("Registration failed (HTTP 503)"));

        parsed = parseKratosError(replyWith(429, QByteArrayLiteral("slow down")), QStringLiteral("Registration failed"));
        QCOMPARE(parsed.kind, FailureKind::Generic);
        QCOMPARE(parsed.message, QStringLiteral("Registration failed (HTTP 429)"));

        parsed = parseKratosError(replyWith(422, compact(QJsonObject{{"ui", QJsonObject{{"messages", QJsonArray{}}}}})),
                                  QStringLiteral("Sign-in failed"));
        QCOMPARE(parsed.kind, FailureKind::InvalidCredentials);
    }

    void responseClassification() {
        HttpReply reply = replyWith(403, compact(QJsonObject{{"error", QJsonObject{{"code", "GEO_BLOCKED"}}}}),
                                    {{"cf-ray", "8a1b2c3d4e5f6071-SJC"}});
        ClassifiedResponse classified = classifyResponse(reply);
        QCOMPARE(classified.presentation, Presentation::RegionUnavailable);
        QCOMPARE(classified.rayId, QStringLiteral("8a1b2c3d4e5f6071-SJC"));

        reply = replyWith(403, QByteArrayLiteral("<html>blocked</html>"), {{"content-type", "text/html; charset=utf-8"}});
        QCOMPARE(classifyResponse(reply).presentation, Presentation::SecurityCheck);

        reply = replyWith(400, QByteArrayLiteral("{}"), {{"cf-mitigated", "challenge"}, {"cf-ray", "bad-ray"}});
        classified = classifyResponse(reply);
        QCOMPARE(classified.presentation, Presentation::SecurityCheck);
        QCOMPARE(classified.rayId, QString());

        reply = replyWith(502, QByteArrayLiteral("{}"));
        QCOMPARE(classifyResponse(reply).presentation, Presentation::ServiceUnavailable);
        reply = replyWith(429, QByteArrayLiteral("{}"), {{"retry-after", "120"}});
        classified = classifyResponse(reply);
        QCOMPARE(classified.presentation, Presentation::RateLimited);
        QCOMPARE(classifyResponse(replyWith(200, QByteArrayLiteral("{}"))).presentation, Presentation::Default);

        HttpReply timedOut;
        timedOut.timedOut = true;
        timedOut.networkError = QStringLiteral("Operation canceled");
        QCOMPARE(classifyResponse(timedOut).presentation, Presentation::Connection);

        AuthResult result = failureFromReply(timedOut, AccountText::sendResetFailed(), FailureKind::Network);
        QCOMPARE(result.presentation, Presentation::Connection);
        QCOMPARE(result.errorDetail, QStringLiteral("timed_out"));
        QCOMPARE(result.statusCode, 0);

        AuthResult limited = failureFromReply(replyWith(429, QByteArrayLiteral("{}")),
                                              AccountText::signInFailed(), FailureKind::Generic);
        QCOMPARE(limited.presentation, Presentation::RateLimited);
        QCOMPARE(limited.errorDetail, QStringLiteral("kratos: generic (HTTP 429)"));
    }

    void presentationCopy() {
        QCOMPARE(AccountText::presentationMessage(Presentation::Default, {}), QStringLiteral("Sign-in failed. Please try again."));
        QCOMPARE(AccountText::presentationMessage(Presentation::Default, "fallback"), QStringLiteral("fallback"));
        QCOMPARE(AccountText::presentationMessage(Presentation::Connection, "fallback"),
                 QStringLiteral("couldn't reach kivi — check your internet, then try again"));
        QCOMPARE(AccountText::presentationMessage(Presentation::RateLimited, {}),
                 QStringLiteral("Too many sign-in attempts. Wait a minute, then try again."));
        QCOMPARE(AccountText::presentationMessage(Presentation::RegionUnavailable, {}),
                 QStringLiteral("Kivi sign-in isn't available in your region yet. If you're using a VPN or proxy, turn it off, then try again."));
        QCOMPARE(AccountText::presentationMessage(Presentation::SecurityCheck, {}),
                 QStringLiteral("Your network was stopped by a security check. Try a different network."));
        QCOMPARE(AccountText::presentationMessage(Presentation::ServiceUnavailable, {}),
                 QStringLiteral("Kivi sign-in is having trouble right now. Please try again in a bit."));
        QCOMPARE(AccountText::presentationMessage(Presentation::Storage, {}),
                 QStringLiteral("Kivi couldn't save your sign-in on this PC. Free up some disk space or check that your user folder isn't read-only, then try again."));
        QCOMPARE(AccountText::userMessage(FailureKind::InvalidCredentials),
                 QStringLiteral("Check the details you entered and try again."));
        QCOMPARE(AccountText::userMessage(FailureKind::PasswordRejected),
                 QStringLiteral("This password has appeared in a known data breach. Please choose a different password."));
        QCOMPARE(AccountText::userMessage(FailureKind::PasswordTooSimilar),
                 QStringLiteral("This password is too close to your email address. Please choose one that doesn't contain your email name."));
        QCOMPARE(AccountText::userMessage(FailureKind::EmailAliasRejected),
                 QStringLiteral("Email addresses with a '+' can't be used. Please sign up with your main email address."));
        QCOMPARE(AccountText::userMessage(FailureKind::CompanyEmailRequiresSso),
                 QStringLiteral("This looks like a company email. Please use Continue with Google instead."));
        QCOMPARE(AccountText::userMessage(FailureKind::Generic), QString());
        QCOMPARE(AccountText::orgUserMessage(QStringLiteral("NOT_AN_ORG_MEMBER")),
                 QStringLiteral("We're still finishing setting up your account — please try again in a moment."));
        QCOMPARE(AccountText::orgUserMessage(QStringLiteral("WORKSPACE_ACCESS_DENIED")),
                 QStringLiteral("We're still finishing setting up your account — please try again in a moment."));
        QCOMPARE(AccountText::orgUserMessage(QStringLiteral("IP_NOT_ALLOWED")),
                 QStringLiteral("Your organization doesn't allow Kivi on this network. Try a different network, or ask your admin."));
        QCOMPARE(AccountText::orgUserMessage(QStringLiteral("OTHER")), QString());
        QCOMPARE(AccountText::passwordSignInInvalidCredentials(),
                 QStringLiteral("That email and password don't match. Check them and try again."));
        QCOMPARE(AccountText::signUpFailed(), QStringLiteral("Couldn’t create your account. Please try again."));
        QCOMPARE(AccountText::googleFailed(),
                 QStringLiteral("Couldn’t complete Google sign-in. Please try again, or sign in with your email and password."));
        QCOMPARE(AccountText::linkingFailed(), QStringLiteral("We couldn't link your Google account. Please try again."));
        QCOMPARE(AccountText::wrongCode(),
                 QStringLiteral("That code didn't work. Use the code from the most recent email, or tap resend code."));
        QCOMPARE(AccountText::expiredCode(), QStringLiteral("That code has expired. Tap resend code to get a new one."));
        QCOMPARE(AccountText::updatePasswordConflict(),
                 QStringLiteral("Couldn't update your password — this can happen if the reset link was already used. Request a fresh reset email and try again."));
    }

    void supportErrorLine_data() {
        QTest::addColumn<QString>("errorDetail");
        QTest::addColumn<QString>("failureReason");
        QTest::addColumn<int>("presentation");
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("expected");

        QTest::newRow("detail as is") << "kratos: code_expired (HTTP 410)" << "" << 0 << 410
                                      << "kratos: code_expired (HTTP 410)";
        QTest::newRow("failure reason snake") << "" << "Timeout" << 0 << 0 << "timeout";
        QTest::newRow("presentation only") << "" << "" << 1 << 0 << "connection";
        QTest::newRow("status appended") << "kratos: password_rejected" << "" << 0 << 422
                                         << "kratos: password_rejected (HTTP 422)";
        QTest::newRow("status already") << "kratos: password_rejected (HTTP 422)" << "" << 0 << 422
                                        << "kratos: password_rejected (HTTP 422)";
        QTest::newRow("prefix presentation") << "kratos: generic (HTTP 403)" << "" << 4 << 403
                                             << "region_unavailable; kratos: generic (HTTP 403)";
        QTest::newRow("already prefixed") << "security_check; kratos: generic" << "" << 5 << 0
                                          << "security_check; kratos: generic";
    }

    void supportErrorLine() {
        QFETCH(QString, errorDetail);
        QFETCH(QString, failureReason);
        QFETCH(int, presentation);
        QFETCH(int, status);
        QFETCH(QString, expected);
        AuthResult result;
        result.errorDetail = errorDetail;
        result.failureReason = failureReason;
        result.presentation = static_cast<Presentation>(presentation);
        result.statusCode = status;
        QCOMPARE(SupportMail::errorLine(result), expected);
    }

    void supportMailBody() {
        const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-25T12:00:00Z"), Qt::ISODate);
        SupportReport report;
        report.result = AuthResult::failure({});
        report.result.presentation = Presentation::Connection;
        report.result.errorDetail = QStringLiteral("timed_out");
        report.shownMessage = AccountText::presentationMessage(Presentation::Connection, {});
        report.step = QStringLiteral("SignIn");
        report.accountEmail = QStringLiteral("  demo@example.com  ");
        report.appVersion = QStringLiteral("0.1.0");
        report.osVersion = QStringLiteral("Test Linux 6.8");
        report.nowUtc = now;
        QString body = SupportMail::body(report);
        const QStringList lines = body.split(QLatin1Char('\n'));
        QCOMPARE(lines.mid(0, 11),
                 (QStringList{QStringLiteral("Hi Kivi team,"), QString(), QStringLiteral("I can't sign in to Kivi."),
                              QString(), QStringLiteral("— details for support (please keep) —"),
                              QStringLiteral("Kivi showed: couldn't reach kivi — check your internet, then try again"),
                              QStringLiteral("Step: SignIn"), QStringLiteral("Error: connection; timed_out"),
                              QStringLiteral("Account email: demo@example.com"), QStringLiteral("Kivi version: 0.1.0"),
                              QStringLiteral("Linux: Test Linux 6.8")}));
        QCOMPARE(lines.last(), QStringLiteral("Time (UTC): 2026-12-25T12:00:00Z"));

        report.accountEmail.clear();
        report.result.rayId = QStringLiteral("8a1b2c3d4e5f6071-SJC");
        report.hasLastResponse = true;
        report.lastResponse = ResponseTrace{QStringLiteral("login.sarvam.ai"),
                                            QStringLiteral("/identity/self-service/login"),
                                            422,
                                            QStringLiteral("8a1b2c3d4e5f6071-SJC"),
                                            now.addSecs(-30)};
        body = SupportMail::body(report);
        QVERIFY(body.contains(QStringLiteral("\nRay ID: 8a1b2c3d4e5f6071-SJC\n")));
        QVERIFY(body.contains(QStringLiteral("Last server response: HTTP 422 from login.sarvam.ai/identity/self-service/login at 2026-12-25T11:59:30Z\n")));
        QVERIFY(!body.contains(QStringLiteral("Account email:")));

        report.result.rayId.clear();
        body = SupportMail::body(report);
        QVERIFY(body.contains(QStringLiteral("\nRay ID: 8a1b2c3d4e5f6071-SJC\n")));

        report.hasLastResponse = true;
        report.lastResponse.atUtc = now.addMSecs(-60000);
        body = SupportMail::body(report);
        QVERIFY(body.contains(QStringLiteral("\nRay ID: 8a1b2c3d4e5f6071-SJC\n")));
        report.hasLastResponse = true;
        report.lastResponse.atUtc = now.addMSecs(-60001);
        body = SupportMail::body(report);
        QVERIFY(!body.contains(QStringLiteral("Ray ID:")));
        QVERIFY(body.contains(QStringLiteral(" ray 8a1b2c3d4e5f6071-SJC")));

        report.lastResponse.atUtc = now.addSecs(5);
        body = SupportMail::body(report);
        QVERIFY(body.contains(QStringLiteral("Ray ID: 8a1b2c3d4e5f6071-SJC")));
        report.lastResponse.atUtc = now.addSecs(6);
        body = SupportMail::body(report);
        QVERIFY(!body.contains(QStringLiteral("Ray ID:")));

        report.result.rayId = QStringLiteral("chosen-ray");
        report.lastResponse.atUtc = now.addSecs(-10);
        body = SupportMail::body(report);
        QVERIFY(body.contains(QStringLiteral("Ray ID: chosen-ray")));
        QVERIFY(body.contains(QStringLiteral(" ray 8a1b2c3d4e5f6071-SJC")));
    }

    void supportMailLink() {
        QCOMPARE(SupportMail::subject(), QStringLiteral("Kivi sign-in problem"));
        const QString body = QStringLiteral("Hi Kivi team,\nKivi showed: couldn't reach kivi");
        const QString uri = SupportMail::mailto(body);
        QVERIFY(uri.startsWith(QStringLiteral("mailto:contact@heykivi.ai?subject=Kivi%20sign-in%20problem&body=")));
        QVERIFY(uri.contains(QStringLiteral("%0A")));
        QVERIFY(uri.contains(QStringLiteral("couldn%27t%20reach")));
        const int bodyStart = uri.indexOf(QStringLiteral("&body=")) + 6;
        const QString decoded = QUrl::fromPercentEncoding(uri.mid(bodyStart).toLatin1());
        QCOMPARE(decoded, body);
    }

    void resendCooldown() {
        qint64 now = 1000000;
        ResendCooldown cooldown(30000, [&] { return now; });
        QVERIFY(cooldown.isReady());
        QCOMPARE(cooldown.secondsLeft(), 0);
        cooldown.start();
        QCOMPARE(cooldown.secondsLeft(), 30);
        QVERIFY(!cooldown.isReady());
        now += 500;
        QCOMPARE(cooldown.secondsLeft(), 30);
        now += 500;
        QCOMPARE(cooldown.secondsLeft(), 29);
        now += 28000;
        QCOMPARE(cooldown.secondsLeft(), 1);
        now += 999;
        QCOMPARE(cooldown.secondsLeft(), 1);
        now += 1;
        QCOMPARE(cooldown.secondsLeft(), 0);
        QVERIFY(cooldown.isReady());
        cooldown.start();
        QCOMPARE(cooldown.secondsLeft(), 30);
        cooldown.reset();
        QCOMPARE(cooldown.secondsLeft(), 0);
    }
};

QTEST_GUILESS_MAIN(SignupCopyTests)
#include "signup_copy_tests.moc"
