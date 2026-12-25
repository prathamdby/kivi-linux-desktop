// The account module as the service drives it: sign in, what a sign-in reads,
// and sign out.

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
};

QTEST_MAIN(AccountModuleTests)
#include "account_module_tests.moc"
