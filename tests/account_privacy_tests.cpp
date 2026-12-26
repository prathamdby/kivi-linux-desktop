// Privacy commands and the helpers they share with the old daemon.

#include <QtTest>

#include "account/privacy.h"

#include "support/fake_account.h"

using namespace support;

namespace {

int countRequests(const AccountRig &rig, const QByteArray &path, const QByteArray &method = {}) {
    int found = 0;
    for (const FakeSarvam::Request &request : rig.sarvam.requests) {
        if (request.path == path && (method.isEmpty() || request.method == method))
            ++found;
    }
    return found;
}

QJsonObject requestBody(const AccountRig &rig, const QByteArray &path, const QByteArray &method) {
    for (auto it = rig.sarvam.requests.crbegin(); it != rig.sarvam.requests.crend(); ++it) {
        if (it->path == path && it->method == method)
            return QJsonDocument::fromJson(it->body).object();
    }
    return {};
}

const QString kServerProblem =
    QStringLiteral("We couldn't save this. We had a problem on our side. Try again in a moment.");

QJsonObject privacyState(const AccountRig &rig) {
    return rig.topic(QStringLiteral("privacy")).value(QStringLiteral("state")).toObject();
}

} // namespace

class AccountPrivacyTests : public QObject {
    Q_OBJECT

private slots:
    void privacyHelpers() {
        const QJsonObject ownerOrg{
            {QStringLiteral("org_id"), QStringLiteral("org-1")},
            {QStringLiteral("name"), QStringLiteral("Pratham's Organisation")},
            {QStringLiteral("is_default"), true},
            {QStringLiteral("role"), QStringLiteral("owner")},
        };
        const QJsonObject memberOrg{
            {QStringLiteral("org_id"), QStringLiteral("org-2")},
            {QStringLiteral("name"), QStringLiteral("Other")},
            {QStringLiteral("role"), QStringLiteral("member")},
        };
        const QJsonDocument organizations(QJsonArray{memberOrg, ownerOrg});
        const Kivi::OrgRoleInfo owner = Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-1"));
        QVERIFY(owner.known);
        QVERIFY(owner.canEdit);
        QCOMPARE(owner.orgName, QStringLiteral("Pratham's Organisation"));
        const Kivi::OrgRoleInfo member = Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-2"));
        QVERIFY(member.known);
        QVERIFY(!member.canEdit);
        QCOMPARE(member.orgName, QStringLiteral("Other"));
        const Kivi::OrgRoleInfo fallback = Kivi::orgRoleFromOrganizations(organizations, QString());
        QVERIFY(fallback.known);
        QVERIFY(fallback.canEdit);
        const Kivi::OrgRoleInfo unmatched =
            Kivi::orgRoleFromOrganizations(organizations, QStringLiteral("org-missing"));
        QVERIFY(!unmatched.known);
        QVERIFY(!unmatched.canEdit);
        QVERIFY(!Kivi::orgRoleFromOrganizations(QJsonDocument(), QStringLiteral("org-1")).known);
        const QJsonObject deletion = Kivi::normalizeDeletionRequest(
            QJsonObject{{QStringLiteral("id"), QStringLiteral("del-2")},
                        {QStringLiteral("user_id"), QStringLiteral("u")},
                        {QStringLiteral("workspace_id"), QStringLiteral("w")},
                        {QStringLiteral("purge_at"), QStringLiteral("2027-01-01T00:00:00Z")},
                        {QStringLiteral("completed_at"), QStringLiteral("2027-01-08T00:00:00Z")},
                        {QStringLiteral("status"), QStringLiteral("cancelled")}});
        QCOMPARE(deletion.value(QStringLiteral("id")).toString(), QStringLiteral("del-2"));
        QCOMPARE(deletion.value(QStringLiteral("workspaceId")).toString(), QStringLiteral("w"));
        QCOMPARE(deletion.value(QStringLiteral("completedAt")).toString(), QStringLiteral("2027-01-08T00:00:00Z"));
        QCOMPARE(deletion.value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
        QVERIFY(Kivi::normalizeDeletionRequest(QJsonObject()).isEmpty());

        const QJsonObject retentionDisabled = Kivi::buildRetentionSettingsRequest(false);
        QCOMPARE(retentionDisabled.value(QStringLiteral("data_retention_enabled")), QJsonValue(false));
        const QJsonObject retentionEnabled = Kivi::buildRetentionSettingsRequest(true);
        QCOMPARE(retentionEnabled.value(QStringLiteral("data_retention_enabled")), QJsonValue(true));
        const QJsonObject zdrBody = Kivi::buildOrgPolicyRequest(true, std::nullopt);
        QCOMPARE(zdrBody.value(QStringLiteral("enforce_zdr")).toBool(), true);
        QVERIFY(!zdrBody.contains(QStringLiteral("privacy_mode")));
        const QJsonObject trainingBody = Kivi::buildOrgPolicyRequest(std::nullopt, true);
        QCOMPARE(trainingBody.value(QStringLiteral("privacy_mode")).toBool(), true);
        QCOMPARE(trainingBody.value(QStringLiteral("enforce_privacy_mode")).toBool(), true);
        QVERIFY(!trainingBody.contains(QStringLiteral("enforce_zdr")));
    }

    void signedOutPrivacyIsRefused() {
        AccountRig rig;
        QVERIFY(rig.start());
        for (const char *command : {"privacy_get", "privacy_set_retention", "privacy_schedule_deletion",
                                    "privacy_cancel_deletion", "privacy_set_org_policy"}) {
            const auto answer = rig.call(QLatin1String(command));
            QCOMPARE(answer->count, 1);
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(), QStringLiteral("Sign in to manage privacy and data."));
        }
    }

    void privacyGetPublishesTheNormalizedState() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        const QByteArray remote = compactJson(
            {{"privacy_mode", false},
             {"data_retention_enabled", false},
             {"zdr_active", false},
             {"enforced_by_org", true},
             {"org_policy", QJsonObject{{"org_id", "org-1"},
                                        {"enforce_zdr", false},
                                        {"privacy_mode", true},
                                        {"enforce_privacy_mode", false}}},
             {"pending_deletion", QJsonObject{{"id", "del-1"},
                                              {"user_id", "user-1"},
                                              {"org_id", "org-1"},
                                              {"requested_at", "2026-12-24T10:00:00Z"},
                                              {"purge_at", "2026-12-31T10:00:00Z"},
                                              {"status", "pending"}}}});
        rig.sarvam.respond = [remote](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, remote};
            if (request.path == "/api/v2/me/orgs-with-workspaces") {
                return FakeSarvam::Response{
                    200, compactJson({{"orgs", QJsonArray{QJsonObject{{"org_id", "org-1"},
                                                                      {"name", "Pratham's Organisation"},
                                                                      {"is_default", true},
                                                                      {"role", "owner"}}}}})};
            }
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());

        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QCOMPARE(answer->result.value(QStringLiteral("data_retention_enabled")).toBool(), false);
        const QJsonObject state = privacyState(rig);
        QCOMPARE(state.value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("trainingOptOut")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("zdrActive")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgCanEdit")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgName")).toString(), QStringLiteral("Pratham's Organisation"));
        QCOMPARE(state.value(QStringLiteral("pendingDeletion")).toObject().value(QStringLiteral("id")).toString(),
                 QStringLiteral("del-1"));
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(), QString());
    }

    void changesWaitUntilPrivacyHasLoaded() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, "{}", 0, true};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        const auto retention = rig.call(QStringLiteral("privacy_set_retention"), {{"enabled", false}});
        const auto schedule = rig.call(QStringLiteral("privacy_schedule_deletion"));
        const auto cancel = rig.call(QStringLiteral("privacy_cancel_deletion"));
        const auto policy = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", true}});
        for (const auto &answer : {retention, schedule, cancel, policy}) {
            QCOMPARE(answer->count, 1);
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(),
                     QStringLiteral("Privacy settings are still loading. Try again."));
        }
        QCOMPARE(countRequests(rig, "/v1/privacy-settings", "PUT"), 0);
        QCOMPARE(countRequests(rig, "/v1/privacy-settings/deletion-request"), 0);
        QCOMPARE(countRequests(rig, "/v1/org/privacy-policy"), 0);
    }

    void retentionChangeSendsTheSetting() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());

        const auto off = rig.call(QStringLiteral("privacy_set_retention"), {{"enabled", false}});
        QTRY_COMPARE(off->count, 1);
        QVERIFY(off->ok);
        QCOMPARE(requestBody(rig, "/v1/privacy-settings", "PUT"), Kivi::buildRetentionSettingsRequest(false));
        QCOMPARE(privacyState(rig).value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QVERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());

        const auto on = rig.call(QStringLiteral("privacy_set_retention"), {});
        QTRY_COMPARE(on->count, 1);
        QVERIFY(on->ok);
        QCOMPARE(requestBody(rig, "/v1/privacy-settings", "PUT"), Kivi::buildRetentionSettingsRequest(true));
        QCOMPARE(privacyState(rig).value(QStringLiteral("dataRetentionEnabled")).toBool(), true);
    }

    void scheduleAndCancelDeletionAreRecorded() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());

        const auto schedule = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(schedule->count, 1);
        QVERIFY(schedule->ok);
        QCOMPARE(countRequests(rig, "/v1/privacy-settings/deletion-request", "POST"), 1);
        QCOMPARE(requestBody(rig, "/v1/privacy-settings/deletion-request", "POST"), QJsonObject());
        const QJsonObject pending = privacyState(rig).value(QStringLiteral("pendingDeletion")).toObject();
        QCOMPARE(pending.value(QStringLiteral("id")).toString(), QStringLiteral("del-1"));
        QCOMPARE(pending.value(QStringLiteral("status")).toString(), QStringLiteral("pending"));
        QCOMPARE(pending.value(QStringLiteral("purgeAt")).toString(), QStringLiteral("2100-06-22T10:00:00Z"));
        {
            DeletionLedger ledger(rig.ledgerFile(), rig.wipeOwedFile());
            const DeletionState recorded = ledger.read(QStringLiteral("user-1"));
            QCOMPARE(recorded.pendingId, QStringLiteral("del-1"));
            QVERIFY(recorded.pendingPurgeAt.isValid());
            QVERIFY(!recorded.reconciliationRequired);
        }

        const auto cancel = rig.call(QStringLiteral("privacy_cancel_deletion"));
        QTRY_COMPARE(cancel->count, 1);
        QVERIFY(cancel->ok);
        QCOMPARE(countRequests(rig, "/v1/privacy-settings/deletion-request", "DELETE"), 1);
        QVERIFY(requestBody(rig, "/v1/privacy-settings/deletion-request", "DELETE").isEmpty());
        QVERIFY(privacyState(rig).value(QStringLiteral("pendingDeletion")).isNull());
        {
            DeletionLedger ledger(rig.ledgerFile(), rig.wipeOwedFile());
            QVERIFY(ledger.read(QStringLiteral("user-1")).pendingId.isEmpty());
        }
    }

    void unconfirmedDeletionIsNotRecorded() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QByteArray body = compactJson({{"id", "del-9"},
                                       {"user_id", "someone-else"},
                                       {"status", "pending"},
                                       {"purge_at", "2100-01-01T00:00:00Z"}});
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings/deletion-request")
                return FakeSarvam::Response{200, body};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());

        const auto mismatch = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(mismatch->count, 1);
        QVERIFY(!mismatch->ok);
        QCOMPARE(mismatch->error.english(), kServerProblem);
        QVERIFY(privacyState(rig).value(QStringLiteral("pendingDeletion")).isNull());

        body = compactJson({{"id", "del-9"}, {"user_id", "user-1"}, {"status", "pending"}, {"purge_at", "tomorrow"}});
        const auto badTime = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(badTime->count, 1);
        QVERIFY(!badTime->ok);
        QCOMPARE(badTime->error.english(), kServerProblem);

        body = compactJson({{"id", "del-9"}, {"status", "cancelled"}, {"purge_at", "2100-01-01T00:00:00Z"}});
        const auto wrongStatus = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(wrongStatus->count, 1);
        QVERIFY(!wrongStatus->ok);
        QCOMPARE(wrongStatus->error.english(), kServerProblem);
        {
            DeletionLedger ledger(rig.ledgerFile(), rig.wipeOwedFile());
            QVERIFY(ledger.read(QStringLiteral("user-1")).pendingId.isEmpty());
            QVERIFY(ledger.read(QStringLiteral("user-1")).reconciliationRequired);
        }
    }

    void orgPolicyRefusesUntilAnOwnerSendsAChange() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QByteArray role = "member";
        bool training = false;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/org/privacy-policy") {
                const QJsonObject sent = QJsonDocument::fromJson(request.body).object();
                training = sent.value(QStringLiteral("privacy_mode")).toBool(training);
            }
            if (request.path == "/v1/privacy-settings" && training) {
                return FakeSarvam::Response{
                    200, compactJson({{"org_policy", QJsonObject{{"org_id", "org-1"},
                                                                 {"privacy_mode", true},
                                                                 {"enforce_privacy_mode", true}}}})};
            }
            if (request.path == "/api/v2/me/orgs-with-workspaces") {
                return FakeSarvam::Response{
                    200, compactJson({{"orgs", QJsonArray{QJsonObject{{"org_id", "org-1"},
                                                                      {"name", "Demo Team"},
                                                                      {"role", QString::fromLatin1(role)},
                                                                      {"is_default", true}}}}})};
            }
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());

        const auto member = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", true}});
        QCOMPARE(member->count, 1);
        QVERIFY(!member->ok);
        QCOMPARE(member->error.english(), QStringLiteral("Only an organization owner can change this."));
        QCOMPARE(countRequests(rig, "/v1/org/privacy-policy"), 0);

        role = "owner";
        const auto reload = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(reload->count, 1);
        QVERIFY(reload->ok);
        QVERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());

        const auto missing = rig.call(QStringLiteral("privacy_set_org_policy"));
        QCOMPARE(missing->count, 1);
        QVERIFY(!missing->ok);
        QCOMPARE(missing->error.english(), QStringLiteral("Missing organization policy change."));

        const int before = countRequests(rig, "/v1/org/privacy-policy", "PUT");
        const auto changed = rig.call(QStringLiteral("privacy_set_org_policy"), {{"privacyMode", true}});
        QTRY_COMPARE(changed->count, 1);
        QVERIFY(changed->ok);
        QCOMPARE(countRequests(rig, "/v1/org/privacy-policy", "PUT"), before + 1);
        QCOMPARE(requestBody(rig, "/v1/org/privacy-policy", "PUT"),
                 Kivi::buildOrgPolicyRequest(std::nullopt, true));
        QCOMPARE(privacyState(rig).value(QStringLiteral("trainingOptOut")).toBool(), true);
        QCOMPARE(privacyState(rig).value(QStringLiteral("enforcePrivacyMode")).toBool(), true);

        const auto zdr = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", false}});
        QTRY_COMPARE(zdr->count, 1);
        QVERIFY(zdr->ok);
        QCOMPARE(requestBody(rig, "/v1/org/privacy-policy", "PUT"), Kivi::buildOrgPolicyRequest(false, std::nullopt));
    }

    void aRefusedSaveIsUndoneAndSaysWhy() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings" && request.method == "PUT")
                return FakeSarvam::Response{400, R"({"error":"retention is locked"})"};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        const auto answer = rig.call(QStringLiteral("privacy_set_retention"), {{"enabled", false}});
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(!answer->ok);
        QCOMPARE(answer->error.english(), QStringLiteral("We couldn't save this. Try again."));
        QVERIFY(privacyState(rig).value(QStringLiteral("dataRetentionEnabled")).toBool());
        QVERIFY(!privacyState(rig).value(QStringLiteral("saving")).toBool());
    }

    void aChoiceShowsWhileItIsBeingSaved() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings" && request.method == "PUT")
                return FakeSarvam::Response{200, "{}", 0, true};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        rig.call(QStringLiteral("privacy_set_retention"), {{"enabled", false}});
        QVERIFY(privacyState(rig).value(QStringLiteral("saving")).toBool());
        QVERIFY(!privacyState(rig).value(QStringLiteral("dataRetentionEnabled")).toBool());
        QVERIFY(!privacyState(rig).value(QStringLiteral("deletionChanging")).toBool());
    }

    void aRunningDeletionChangeIsMarked() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings/deletion-request")
                return FakeSarvam::Response{200, "{}", 0, true};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        rig.call(QStringLiteral("privacy_schedule_deletion"));
        QVERIFY(privacyState(rig).value(QStringLiteral("deletionChanging")).toBool());
        QVERIFY(privacyState(rig).value(QStringLiteral("saving")).toBool());
    }

    void retentionCanBeChangedAfterAReadThatFailed() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings" && request.method == "GET")
                return FakeSarvam::Response{500, "{}"};
            return fakeKivi(request);
        };
        QVERIFY(rig.start());
        QTRY_VERIFY(!rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loading")).toBool());
        const auto answer = rig.call(QStringLiteral("privacy_set_retention"), {{"enabled", false}});
        QTRY_COMPARE(answer->count, 1);
        QCOMPARE(countRequests(rig, "/v1/privacy-settings", "PUT"), 1);
    }

    // What the organisation-policy tests share: an owner, and a server whose
    // policy save and later reads are answered as each test says.
    static void ownerWith(AccountRig &rig, int saveStatus, int laterReadStatus, bool zdrAfter) {
        auto saved = std::make_shared<bool>(false);
        rig.sarvam.respond = [saved, saveStatus, laterReadStatus, zdrAfter](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/me/orgs-with-workspaces") {
                return FakeSarvam::Response{200, compactJson({{"orgs", QJsonArray{QJsonObject{{"org_id", "org-1"},
                                                                                              {"role", "owner"}}}}})};
            }
            if (request.path == "/v1/org/privacy-policy") {
                *saved = true;
                return FakeSarvam::Response{saveStatus, compactJson({{"enforce_zdr", false}})};
            }
            if (request.path == "/v1/privacy-settings") {
                if (*saved && laterReadStatus != 200)
                    return FakeSarvam::Response{laterReadStatus, "{}"};
                const bool zdr = *saved ? zdrAfter : true;
                return FakeSarvam::Response{200, compactJson({{"data_retention_enabled", !zdr},
                                                              {"org_policy", QJsonObject{{"org_id", "org-1"},
                                                                                         {"enforce_zdr", zdr}}}})};
            }
            return fakeKivi(request);
        };
    }

    void turningZdrOffReadsTheSettingsAgain() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        ownerWith(rig, 200, 200, false);
        QVERIFY(rig.start());
        QTRY_VERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());
        const auto answer = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", false}});
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(privacyState(rig).value(QStringLiteral("retentionKnown")).toBool());
        QVERIFY(privacyState(rig).value(QStringLiteral("dataRetentionEnabled")).toBool());
    }

    void turningZdrOffSaysWhenRetentionCannotBeRead() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        ownerWith(rig, 200, 500, false);
        QVERIFY(rig.start());
        QTRY_VERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());
        const auto answer = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", false}});
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(!answer->ok);
        QCOMPARE(answer->error.english(), QStringLiteral("Server retention couldn't be verified. Reopen this "
                                                         "page before relying on this setting."));
        QVERIFY(!privacyState(rig).value(QStringLiteral("retentionKnown")).toBool());
    }

    void anUnclearAnswerIsCheckedAgainstTheServer_data() {
        QTest::addColumn<bool>("zdrAfter");
        QTest::addColumn<bool>("ok");
        QTest::newRow("applied") << false << true;
        QTest::newRow("not applied") << true << false;
    }

    void anUnclearAnswerIsCheckedAgainstTheServer() {
        QFETCH(bool, zdrAfter);
        QFETCH(bool, ok);
        AccountRig rig;
        QVERIFY(rig.seedSession());
        ownerWith(rig, 503, 200, zdrAfter);
        QVERIFY(rig.start());
        QTRY_VERIFY(privacyState(rig).value(QStringLiteral("orgCanEdit")).toBool());
        const auto answer = rig.call(QStringLiteral("privacy_set_org_policy"), {{"enforceZdr", false}});
        QTRY_COMPARE(answer->count, 1);
        QCOMPARE(answer->ok, ok);
        if (!ok) {
            QCOMPARE(answer->error.english(), QStringLiteral("We couldn't save this. We had a problem on our "
                                                             "side. Try again in a moment."));
        }
        QCOMPARE(privacyState(rig).value(QStringLiteral("enforceZdr")).toBool(), zdrAfter);
    }
};

QTEST_MAIN(AccountPrivacyTests)
#include "account_privacy_tests.moc"
