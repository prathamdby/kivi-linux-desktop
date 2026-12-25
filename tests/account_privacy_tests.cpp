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
        const QJsonObject noPolicyRemote{
            {QStringLiteral("data_retention_enabled"), true},
            {QStringLiteral("org_policy"), QJsonValue::Null},
        };
        const QJsonObject noPolicy = Kivi::normalizePrivacyState(noPolicyRemote, {});
        QCOMPARE(noPolicy.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QCOMPARE(noPolicy.value(QStringLiteral("enforceZdr")).toBool(), false);

        const QJsonObject remote{
            {QStringLiteral("privacy_mode"), false},
            {QStringLiteral("data_retention_enabled"), false},
            {QStringLiteral("zdr_active"), false},
            {QStringLiteral("enforced_by_org"), true},
            {QStringLiteral("org_policy"), QJsonObject{
                {QStringLiteral("org_id"), QStringLiteral("org-1")},
                {QStringLiteral("enforce_zdr"), false},
                {QStringLiteral("privacy_mode"), true},
                {QStringLiteral("enforce_privacy_mode"), false},
            }},
            {QStringLiteral("pending_deletion"), QJsonObject{
                {QStringLiteral("id"), QStringLiteral("del-1")},
                {QStringLiteral("user_id"), QStringLiteral("user-1")},
                {QStringLiteral("org_id"), QStringLiteral("org-1")},
                {QStringLiteral("requested_at"), QStringLiteral("2026-12-24T10:00:00Z")},
                {QStringLiteral("purge_at"), QStringLiteral("2026-12-31T10:00:00Z")},
                {QStringLiteral("status"), QStringLiteral("pending")},
            }},
        };
        const QJsonObject state = Kivi::normalizePrivacyState(remote, owner);
        QCOMPARE(state.value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("trainingOptOut")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("zdrActive")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("enforcedByOrg")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgRoleKnown")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgCanEdit")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("orgId")).toString(), QStringLiteral("org-1"));
        QCOMPARE(state.value(QStringLiteral("pendingDeletion")).toObject().value(QStringLiteral("id")).toString(),
                 QStringLiteral("del-1"));
        QCOMPARE(state.value(QStringLiteral("pendingDeletion")).toObject().value(QStringLiteral("purgeAt")).toString(),
                 QStringLiteral("2026-12-31T10:00:00Z"));

        const QJsonObject updated = Kivi::applyOrgPolicyUpdate(
            state, QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-1")},
                               {QStringLiteral("enforce_zdr"), true},
                               {QStringLiteral("privacy_mode"), false},
                               {QStringLiteral("enforce_privacy_mode"), true}});
        QCOMPARE(updated.value(QStringLiteral("enforceZdr")).toBool(), true);
        QCOMPARE(updated.value(QStringLiteral("trainingOptOut")).toBool(), false);
        QCOMPARE(updated.value(QStringLiteral("zdrActive")).toBool(), true);
        QCOMPARE(updated.value(QStringLiteral("orgPolicyKnown")).toBool(), true);
        QJsonObject retentionOn = state;
        retentionOn.insert(QStringLiteral("dataRetentionEnabled"), true);
        retentionOn.insert(QStringLiteral("zdrActive"), false);
        const QJsonObject retentionForced = Kivi::applyOrgPolicyUpdate(
            retentionOn, QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-1")},
                                     {QStringLiteral("enforce_zdr"), true}});
        QCOMPARE(retentionForced.value(QStringLiteral("dataRetentionEnabled")).toBool(), false);
        QCOMPARE(retentionForced.value(QStringLiteral("zdrActive")).toBool(), true);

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
        QCOMPARE(mismatch->error.english(), QStringLiteral("Kivi did not confirm the deletion request."));
        QVERIFY(privacyState(rig).value(QStringLiteral("pendingDeletion")).isNull());

        body = compactJson({{"id", "del-9"}, {"user_id", "user-1"}, {"status", "pending"}, {"purge_at", "tomorrow"}});
        const auto badTime = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(badTime->count, 1);
        QVERIFY(!badTime->ok);
        QCOMPARE(badTime->error.english(),
                 QStringLiteral("Kivi did not confirm when the deletion will run."));

        body = compactJson({{"id", "del-9"}, {"status", "cancelled"}, {"purge_at", "2100-01-01T00:00:00Z"}});
        const auto wrongStatus = rig.call(QStringLiteral("privacy_schedule_deletion"));
        QTRY_COMPARE(wrongStatus->count, 1);
        QVERIFY(!wrongStatus->ok);
        QCOMPARE(wrongStatus->error.english(), QStringLiteral("Kivi did not confirm the deletion request."));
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
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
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

    void aServerErrorIsShownAsSent() {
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
        QCOMPARE(answer->error.english(), QStringLiteral("retention is locked"));
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("error")).toString(),
                 QStringLiteral("retention is locked"));
    }
};

QTEST_MAIN(AccountPrivacyTests)
#include "account_privacy_tests.moc"
