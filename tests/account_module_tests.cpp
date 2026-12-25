// The account module as the service drives it: sign in, what a sign-in reads,
// and sign out.

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QtTest>

#include "support/fake_account.h"

using namespace support;

class AccountModuleTests : public QObject {
    Q_OBJECT

private slots:
    void passwordSignInReadsTheAccountAndSignOutForgetsIt() {
        AccountRig rig;
        QVERIFY(rig.start());
        QVERIFY(!rig.account->scope());

        const auto signIn = rig.call("login_password", {{"email", " demo@example.com "}, {"password", "secret"}});
        QCOMPARE(signIn->count, 1);
        QVERIFY(signIn->result.value("busy").toBool());
        QTRY_VERIFY(rig.account->signInState().signedIn);
        QCOMPARE(rig.account->scope()->orgId, QString("org-1"));
        QVERIFY(QFile::exists(rig.sessionFile()));
        QTRY_VERIFY(rig.topic("privacy").value("loaded").toBool());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());

        const auto signOut = rig.call("sign_out");
        QCOMPARE(signOut->count, 1);
        QVERIFY(!rig.account->scope());
        QCOMPARE(rig.take.signOuts, 1);
        QVERIFY(!QFile::exists(rig.sessionFile()));
        QVERIFY(!rig.topic("privacy").value("loaded").toBool());
        QTRY_COMPARE(rig.sarvam.count("/identity/self-service/logout/api", "DELETE"), 1);
    }

    void aWrongPasswordGoesToTheSharedNotice() {
        AccountRig rig;
        QVERIFY(rig.start());
        rig.call("login_password", {{"email", "demo@example.com"}, {"password", "wrong"}});
        QTRY_COMPARE(rig.notices.current, QString("The provided credentials are invalid."));
        QVERIFY(!rig.account->signInState().busy);
        QVERIFY(!rig.account->scope());
    }

    void aRefusedTokenThatCannotBeRefreshedKeepsTheReply() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/edit")
                return FakeSarvam::Response{401, R"({"error":"token_expired"})"};
            if (request.path == "/api/v2/auth/jwt")
                return FakeSarvam::Response{500, "{}"};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        int status = 0;
        QJsonObject body;
        QString error;
        QObject context;
        rig.account->post("//v1/edit", {}, &context,
                          [&](bool, int replied, const QJsonObject &json, const QString &why) {
                              status = replied;
                              body = json;
                              error = why;
                          });
        QTRY_COMPARE(status, 401);
        QCOMPARE(body.value("error").toString(), QString("token_expired"));
        QVERIFY(error.startsWith("Could not start your Kivi session"));
        QCOMPARE(rig.sarvam.count("/v1/edit", "POST"), 1);
    }

    // The browser's time limit is over once the browser has come back.
    void aSlowTokenAfterTheBrowserCameBackStillSignsIn() {
        AccountRig rig;
        const QString bin = rig.root() + "/bin";
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(writeExecutable(bin + "/xdg-open",
                                "#!/bin/sh\ntouch '" + rig.root().toUtf8() + "/opened'\n"));
        ScopedEnv path("PATH", bin.toUtf8() + ":" + qgetenv("PATH"));
        rig.timings.account.googleSignIn = 1500;
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response = fakeKivi(request);
            if (request.path == "/api/v2/auth/jwt")
                response.delayMs = 2000;
            return response;
        };
        QVERIFY(rig.start());
        rig.call("google_signin");
        QTRY_VERIFY(QFile::exists(rig.root() + "/opened"));
        QNetworkAccessManager browser;
        std::unique_ptr<QNetworkReply> page(
            browser.get(QNetworkRequest(QUrl("http://127.0.0.1:51234/callback?code=back"))));
        QTRY_VERIFY_WITH_TIMEOUT(rig.account->signInState().signedIn, 8000);
        QCOMPARE(rig.notices.history, QStringList());
    }
};

QTEST_MAIN(AccountModuleTests)
#include "account_module_tests.moc"
