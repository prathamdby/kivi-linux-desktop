// What this machine believes about retention and organisation policy, and what
// a failed privacy save says.

#include <QtTest>

#include "account/privacy_policy.h"
#include "account/privacy_save_error.h"

using kivi::account::PrivacyPolicy;
using kivi::account::privacySaveError;
using namespace Qt::StringLiterals;

namespace {

QJsonObject remote(bool retention, bool enforceZdr = false, bool training = false, bool zdrActive = false) {
    return {{u"data_retention_enabled"_s, retention},
            {u"zdr_active"_s, zdrActive},
            {u"org_policy"_s, QJsonObject{{u"org_id"_s, u"org-1"_s},
                                          {u"enforce_zdr"_s, enforceZdr},
                                          {u"privacy_mode"_s, training}}}};
}

QJsonObject saved(bool enforceZdr, bool training) {
    return {{u"enforce_zdr"_s, enforceZdr}, {u"privacy_mode"_s, training}};
}

bool flag(const PrivacyPolicy &policy, const QString &key) {
    const QJsonValue value = policy.state().value(key);
    Q_ASSERT(value.isBool());
    return value.toBool();
}

} // namespace

class AccountPrivacyPolicyTests : public QObject {
    Q_OBJECT

private slots:
    void beforeAnyReadRetentionIsKnownAndThePolicyIsNot() {
        const PrivacyPolicy policy;
        QVERIFY(flag(policy, u"retentionKnown"_s));
        QVERIFY(flag(policy, u"dataRetentionEnabled"_s));
        QVERIFY(!flag(policy, u"orgPolicyKnown"_s));
        QVERIFY(!flag(policy, u"zdrActive"_s));
    }

    void aReadMakesBothKnown() {
        PrivacyPolicy policy;
        policy.adopt(remote(false, false, true));
        QVERIFY(flag(policy, u"retentionKnown"_s));
        QVERIFY(flag(policy, u"orgPolicyKnown"_s));
        QVERIFY(!flag(policy, u"dataRetentionEnabled"_s));
        QVERIFY(flag(policy, u"trainingOptOut"_s));
        QVERIFY(flag(policy, u"zdrActive"_s));
        QVERIFY(!flag(policy, u"enforcedByOrg"_s));
        QCOMPARE(policy.state().value(u"orgId"_s).toString(), u"org-1"_s);
    }

    void anOrganisationZdrChangeLeavesEverythingItTouchesUnknown() {
        PrivacyPolicy policy;
        policy.setRole({true, true, u"Team"_s});
        policy.adopt(remote(false, true, false, true));
        QVERIFY(flag(policy, u"zdrActive"_s));

        policy.sendOrgPolicy(false, std::nullopt);
        QVERIFY(!flag(policy, u"orgPolicyKnown"_s));
        QVERIFY(!flag(policy, u"retentionKnown"_s));
        QVERIFY(!flag(policy, u"zdrActive"_s));
        QVERIFY(!flag(policy, u"enforceZdr"_s));
        QVERIFY(!flag(policy, u"orgCanEdit"_s));
        QVERIFY(!policy.canEditOrg());
    }

    void aTrainingChangeKeepsRetentionKnown() {
        PrivacyPolicy policy;
        policy.adopt(remote(true));
        policy.sendOrgPolicy(std::nullopt, true);
        QVERIFY(flag(policy, u"retentionKnown"_s));
        QVERIFY(!flag(policy, u"orgPolicyKnown"_s));
    }

    void confirmedZdrTurnsRetentionOff() {
        PrivacyPolicy policy;
        policy.adopt(remote(true));
        policy.sendOrgPolicy(true, std::nullopt);
        policy.confirmOrgPolicy(saved(true, false), true);
        QVERIFY(flag(policy, u"retentionKnown"_s));
        QVERIFY(!flag(policy, u"dataRetentionEnabled"_s));
        QVERIFY(flag(policy, u"enforceZdr"_s));
        QVERIFY(flag(policy, u"zdrActive"_s));
    }

    void turningZdrOffLeavesRetentionUnknownUntilItIsRead() {
        PrivacyPolicy policy;
        policy.adopt(remote(false, true));
        policy.sendOrgPolicy(false, std::nullopt);
        policy.confirmOrgPolicy(saved(false, false), true);
        QVERIFY(flag(policy, u"orgPolicyKnown"_s));
        QVERIFY(!flag(policy, u"retentionKnown"_s));
        // Unknown retention is never shown as kept on this device only.
        QVERIFY(flag(policy, u"dataRetentionEnabled"_s));
    }

    void doubtHidesWhatWasSent() {
        PrivacyPolicy policy;
        policy.adopt(remote(true));
        policy.sendOrgPolicy(true, std::nullopt);
        policy.doubtOrgPolicy();
        QVERIFY(!flag(policy, u"retentionKnown"_s));
        QVERIFY(!flag(policy, u"orgPolicyKnown"_s));
        QVERIFY(!flag(policy, u"zdrActive"_s));
    }

    void matchesComparesOnlyWhatWasAsked() {
        PrivacyPolicy policy;
        policy.adopt(remote(true, true, false));
        QVERIFY(policy.matches(true, std::nullopt));
        QVERIFY(policy.matches(std::nullopt, false));
        QVERIFY(!policy.matches(false, std::nullopt));
        QVERIFY(!policy.matches(true, true));
    }

    void aFailedSaveSaysWhy_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("offline");
        QTest::addColumn<QString>("sentence");

        QTest::newRow("offline") << 0 << QString() << true
            << u"We couldn't save this. You're offline. Connect to the internet and try again."_s;
        QTest::newRow("no answer") << 0 << QString() << false
            << u"We couldn't save this. We couldn't connect. Check your internet and try again."_s;
        QTest::newRow("signed out") << 401 << QString() << false
            << u"You were signed out, so this didn't save. Sign in and try again."_s;
        QTest::newRow("org enforced") << 403 << u"org_enforced"_s << false
            << u"Your organization enforces zero data retention. This can't be changed here."_s;
        QTest::newRow("org managed") << 403 << u"org_managed"_s << false
            << u"This setting is managed by your organization."_s;
        QTest::newRow("forbidden") << 403 << u"nope"_s << false << u"Only an organization owner can change this."_s;
        QTest::newRow("server") << 503 << QString() << false
            << u"We couldn't save this. We had a problem on our side. Try again in a moment."_s;
        QTest::newRow("other") << 400 << u"retention is locked"_s << false << u"We couldn't save this. Try again."_s;
    }

    void aFailedSaveSaysWhy() {
        QFETCH(int, status);
        QFETCH(QString, code);
        QFETCH(bool, offline);
        QFETCH(QString, sentence);
        const QJsonObject body = code.isEmpty() ? QJsonObject() : QJsonObject{{u"error"_s, code}};
        QCOMPARE(privacySaveError(status, body, offline).english(), sentence);
    }
};

QTEST_GUILESS_MAIN(AccountPrivacyPolicyTests)
#include "account_privacypolicy_tests.moc"
