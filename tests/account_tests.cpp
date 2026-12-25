// Sign-in, tokens and everything fetched for one account.

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "account/api.h"
#include "account/auth.h"
#include "ui/backend.h"
#include "service/daemon.h"
#include "store/history.h"
#include "account/memory.h"
#include "store/retainedaudio.h"
#include "account/privacy.h"
#include "take/protocol.h"
#include "account/styles.h"
#include "account/usage.h"

#include "support/fake_servers.h"
#include "support/files.h"
#include "support/harness.h"

using namespace support;

class AccountTests : public QObject {
    Q_OBJECT

private slots:
    void oauthSignInUrlsAndCallback() {
        const QString landing = QStringLiteral("https://kivi.sarvam.ai/auth/done/windows");
        QCOMPARE(KiviAuth::loginFlowUrl(landing),
                 QStringLiteral("https://login.sarvam.ai/identity/self-service/login/api?return_to=https%3A%2F%2Fkivi.sarvam.ai%2Fauth%2Fdone%2Fwindows&return_session_token_exchange_code=true"));
        const QString googleRedirect = QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth?client_id=abc&scope=openid+email&prompt=select_account");
        QCOMPARE(KiviAuth::googleStartUrl(googleRedirect),
                 QStringLiteral("https://kivi.sarvam.ai/auth/google/start?to=https%3A%2F%2Faccounts.google.com%2Fo%2Foauth2%2Fv2%2Fauth%3Fclient_id%3Dabc%26scope%3Dopenid%2Bemail%26prompt%3Dselect_account"));
        QCOMPARE(KiviAuth::tokenExchangeUrl(QStringLiteral("init/1"), QStringLiteral("code+2")),
                 QStringLiteral("https://login.sarvam.ai/identity/sessions/token-exchange?init_code=init%2F1&return_to_code=code%2B2"));

        QString code, error, flow;
        KiviAuth::parseOAuthCallback(QUrl(QStringLiteral("http://127.0.0.1:51234/callback?code=abc%2F123&flow=fl-1&state=ignored")),
                                     &code, &error, &flow);
        QCOMPARE(code, QStringLiteral("abc/123"));
        QCOMPARE(error, QString());
        QCOMPARE(flow, QStringLiteral("fl-1"));
        KiviAuth::parseOAuthCallback(QUrl(QStringLiteral("http://127.0.0.1:51234/callback?error=access_denied")),
                                     &code, &error, &flow);
        QCOMPARE(code, QString());
        QCOMPARE(error, QStringLiteral("access_denied"));
        QCOMPARE(flow, QString());
    }

    void refreshSendsCurrentTenant_data() {
        QTest::addColumn<QJsonObject>("claims");
        QTest::newRow("org and workspace") << QJsonObject{{"org_id", "org-chosen"},
                                                          {"workspace_id", "workspace-chosen"}};
        QTest::newRow("org only") << QJsonObject{{"org_id", "org-chosen"}};
        QTest::newRow("no claims") << QJsonObject();
    }

    void refreshSendsCurrentTenant() {
        QFETCH(QJsonObject, claims);
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QString session = dir.path() + "/session.json";
        QVERIFY(write(session, compactJson({{"sessionToken", "session-token"},
                                            {"orgJwt", fakeOrgJwt(claims)},
                                            {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                            {"userId", "user-1"}})));
        sarvam.respond = [](const FakeSarvam::Request &) {
            return FakeSarvam::Response{200, compactJson({{"token", "new"}, {"expires_at", "2099-01-01T00:00:00Z"}})};
        };
        AuthClient auth(nullptr, session);
        QVERIFY(auth.loadSaved());
        bool done = false;
        auth.currentBearer([&](bool, const QString &, const QString &) { done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 4000);
        QCOMPARE(sarvam.requests.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(sarvam.requests.first().body).object(), claims);
    }

    void signInSendsNoTenantAndRefreshKeepsIt() {
        QTemporaryDir dir;
        FakeSarvam sarvam;
        QVERIFY(sarvam.start(dir.path() + "/tls"));
        const QJsonObject tenant{{"org_id", "org-default"}, {"workspace_id", "workspace-default"}};
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt") {
                mints.append(QJsonDocument::fromJson(request.body).object());
                return FakeSarvam::Response{
                    200, compactJson({{"token", fakeOrgJwt(tenant)}, {"expires_at", "2099-01-01T00:00:00Z"}})};
            }
            if (request.path.startsWith("/identity/self-service/login/api"))
                return FakeSarvam::Response{
                    200, compactJson({{"id", "f1"},
                                      {"ui", QJsonObject{{"action", "https://login.sarvam.ai/identity/submit"}}}})};
            if (request.path == "/identity/submit")
                return FakeSarvam::Response{200, compactJson({{"session_token", "session-token"}})};
            return FakeSarvam::Response{200, compactJson({{"identity", QJsonObject{{"id", "user-1"}}}})};
        };
        AuthClient auth(nullptr, dir.path() + "/session.json");
        bool signedIn = false;
        auth.signInWithPassword("demo@example.com", "password", [&](bool ok, const QString &) { signedIn = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(signedIn, 4000);
        bool refreshed = false;
        auth.forceRefreshBearer([&](bool ok, const QString &, const QString &) { refreshed = ok; });
        QTRY_VERIFY_WITH_TIMEOUT(refreshed, 4000);
        QCOMPARE(mints, (QList<QJsonObject>{QJsonObject(), tenant}));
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
        const QJsonObject tenant{{"org_id", "org-chosen"}, {"workspace_id", "workspace-chosen"}};
        const QString session = dir.path() + "/session.json";
        QVERIFY(write(session, compactJson({{"sessionToken", "session-token"},
                                            {"orgJwt", fakeOrgJwt(tenant)},
                                            {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                            {"userId", "user-1"}})));
        QList<QJsonObject> mints;
        sarvam.respond = [&](const FakeSarvam::Request &request) {
            mints.append(QJsonDocument::fromJson(request.body).object());
            if (!mints.last().isEmpty() && mints.size() <= refusals)
                return FakeSarvam::Response{403, compactJson({{"error", code}})};
            return FakeSarvam::Response{
                200, compactJson({{"token", fakeOrgJwt(mints.last())}, {"expires_at", "2099-01-01T00:00:00Z"}})};
        };
        AuthClient auth(nullptr, session);
        QVERIFY(auth.loadSaved());
        QSignalSpy tenantChanged(&auth, &AuthClient::tenantChanged);
        bool done = false;
        bool ok = false;
        auth.currentBearer([&](bool result, const QString &, const QString &) {
            done = true;
            ok = result;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QList<QJsonObject> expected(withTenant, tenant);
        expected.append(QList<QJsonObject>(withoutTenant));
        QCOMPARE(mints, expected);
        QCOMPARE(ok, succeeds);
        QVERIFY(auth.signedIn());
        QCOMPARE(auth.orgId(), withoutTenant ? QString() : QStringLiteral("org-chosen"));
        QCOMPARE(auth.workspaceId(), withoutTenant ? QString() : QStringLiteral("workspace-chosen"));
        QCOMPARE(tenantChanged.count(), withoutTenant);
    }

    void takesFollowTheWorkspaceAfterLosingOne() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QJsonObject fallback{{"org_id", org}, {"workspace_id", "33333333-3333-3333-3333-333333333333"}};
        const QJsonObject removed{{"org_id", org}, {"workspace_id", "22222222-2222-2222-2222-222222222222"}};
        DaemonHarness app;
        const QString data = app.dir.path() + "/data";
        QVERIFY(QDir().mkpath(data));
        QVERIFY(write(data + "/session.json", compactJson({{"sessionToken", "session-token"},
                                                           {"orgJwt", fakeOrgJwt(removed)},
                                                           {"orgJwtExpires", "2020-01-01T00:00:00Z"},
                                                           {"userId", "user-1"}})));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt") {
                if (!QJsonDocument::fromJson(request.body).object().isEmpty())
                    return FakeSarvam::Response{403, compactJson({{"error", "WORKSPACE_ACCESS_DENIED"}})};
                return FakeSarvam::Response{
                    200, compactJson({{"token", fakeOrgJwt(fallback)}, {"expires_at", "2099-01-01T00:00:00Z"}})};
            }
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("New words"); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(false));
        QVERIFY(app.dictate());
        QCOMPARE(app.history().size(), 1);
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-7"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", fallback.value("workspace_id")},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QCOMPARE(app.history().size(), 0);
    }

    void usageModel() {
        QCOMPARE(Kivi::formatIndianNumber(100000), QStringLiteral("1,00,000"));
        const QJsonObject weekly{{QStringLiteral("allowed"), true},
                                 {QStringLiteral("disabled"), false},
                                 {QStringLiteral("plan"), QStringLiteral("pro")},
                                 {QStringLiteral("weekly_word_limit"), 100000},
                                 {QStringLiteral("weekly_billable_word_count"), 4791},
                                 {QStringLiteral("weekly_words_remaining"), 95209},
                                 {QStringLiteral("monthly_word_limit"), QJsonValue()},
                                 {QStringLiteral("billable_word_count"), 12191},
                                 {QStringLiteral("words_remaining"), QJsonValue()},
                                 {QStringLiteral("period_end"), QStringLiteral("2027-01-01")}};
        Kivi::PlanUsage usage = Kivi::parseUsage(weekly);
        QVERIFY(usage.valid);
        QVERIFY(usage.weekly);
        QVERIFY(usage.hasLimit);
        QCOMPARE(usage.words, 4791);
        QCOMPARE(usage.limit, 100000);
        QCOMPARE(usage.planDisplay(), QStringLiteral("Pro"));
        QCOMPARE(usage.usageText(), QStringLiteral("4,791 / 1,00,000 words this week"));
        QCOMPARE(usage.tooltip(), QStringLiteral("4,791 of 1,00,000 words this week"));
        QCOMPARE(usage.remainingText(), QStringLiteral("95,209 left"));
        QCOMPARE(usage.resetLine(), QStringLiteral("Resets on Monday"));
        QCOMPARE(usage.wordsBenefit(), QStringLiteral("1,00,000 / week"));
        QVERIFY(!usage.limitReached());
        QVERIFY(usage.isCapped());
        QVERIFY(qAbs(usage.fraction() - 0.04791) < 0.0001);
        QVERIFY(usage.limitText().isEmpty());

        const QJsonObject entitlement{{QStringLiteral("plan"), QStringLiteral("pro")},
                                      {QStringLiteral("grant_applies_to_session"), true},
                                      {QStringLiteral("plan_expires_at"), QStringLiteral("2027-01-10T18:30:00Z")}};
        usage = Kivi::applyEntitlement(usage, entitlement);
        QVERIFY(usage.entitlementLoaded);
        QVERIFY(!usage.hasGrant);
        QVERIFY(usage.licenceText().isEmpty());

        const QJsonObject grantEntitlement{
            {QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), false},
            {QStringLiteral("grant"), QJsonObject{{QStringLiteral("expires_at"), QStringLiteral("2027-01-10T10:00:00Z")},
                                                   {QStringLiteral("org_name"), QStringLiteral("Acme")}}}};
        Kivi::PlanUsage granted = Kivi::applyEntitlement(Kivi::parseUsage(weekly), grantEntitlement);
        QVERIFY(granted.hasGrant);
        QCOMPARE(granted.licenceText(), QStringLiteral("Active until 10 Jan 2027"));
        QCOMPARE(granted.licenceNote(), QStringLiteral("This license is on Acme. Switch to it to use Pro."));

        const QJsonObject personalGrant{
            {QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), false},
            {QStringLiteral("grant"), QJsonObject{{QStringLiteral("expires_at"), QStringLiteral("2027-01-10T10:00:00Z")}}}};
        const Kivi::PlanUsage personal = Kivi::applyEntitlement(Kivi::parseUsage(weekly), personalGrant);
        QVERIFY(personal.hasGrant);
        QCOMPARE(personal.licenceNote(), QStringLiteral("This license is on your personal account. Switch to it to use Pro."));

        const QJsonObject disabled{{QStringLiteral("disabled"), true}};
        QCOMPARE(Kivi::parseUsage(disabled).resetLine(),
                 QStringLiteral("This account is turned off. Contact Sarvam support to turn it back on."));
        const QJsonObject orgDisabled{{QStringLiteral("allowed"), false},
                                      {QStringLiteral("reason"), QStringLiteral("org_disabled")}};
        QCOMPARE(Kivi::parseUsage(orgDisabled).resetLine(),
                 QStringLiteral("This account is turned off. Contact Sarvam support to turn it back on."));

        const QJsonObject blocked{{QStringLiteral("allowed"), false},
                                  {QStringLiteral("reason"), QStringLiteral("weekly_word_limit_exceeded")},
                                  {QStringLiteral("weekly_word_limit"), 1000},
                                  {QStringLiteral("weekly_billable_word_count"), 1000},
                                  {QStringLiteral("weekly_words_remaining"), 0}};
        const Kivi::PlanUsage exhausted = Kivi::parseUsage(blocked);
        QVERIFY(exhausted.limitReached());
        QVERIFY(exhausted.isHigh());
        QCOMPARE(exhausted.fraction(), 1.0);
        QCOMPARE(exhausted.limitText(), QStringLiteral("You've used this week's words. They reset on Monday."));
        QCOMPARE(exhausted.resetLine(), QStringLiteral("You've used this week's words. They reset on Monday."));

        const QJsonObject monthly{{QStringLiteral("allowed"), true},
                                  {QStringLiteral("plan"), QStringLiteral("free")},
                                  {QStringLiteral("billable_word_count"), 4500},
                                  {QStringLiteral("monthly_word_limit"), 5000},
                                  {QStringLiteral("words_remaining"), 500},
                                  {QStringLiteral("period_end"), QStringLiteral("2027-01-01")}};
        const Kivi::PlanUsage monthlyUsage = Kivi::parseUsage(monthly);
        QVERIFY(!monthlyUsage.weekly);
        QCOMPARE(monthlyUsage.usageText(), QStringLiteral("4,500 / 5,000 words this month"));
        QCOMPARE(monthlyUsage.resetLine(), QStringLiteral("Resets on 1 January"));
        QCOMPARE(monthlyUsage.remainingText(), QStringLiteral("500 left"));
        QCOMPARE(monthlyUsage.wordsBenefit(), QStringLiteral("5,000 / month"));
        QVERIFY(monthlyUsage.isHigh());

        const QJsonObject unlimited{{QStringLiteral("allowed"), true},
                                    {QStringLiteral("billable_word_count"), 12},
                                    {QStringLiteral("monthly_word_limit"), QJsonValue()}};
        const Kivi::PlanUsage unlimitedUsage = Kivi::parseUsage(unlimited);
        QVERIFY(!unlimitedUsage.hasLimit);
        QVERIFY(!unlimitedUsage.isCapped());
        QCOMPARE(unlimitedUsage.wordsBenefit(), QStringLiteral("Unlimited"));
        QCOMPARE(unlimitedUsage.usageText(), QStringLiteral("12 words this month"));
    }

    void memoryForestHelpers() {
        const QJsonObject forest{
            {QStringLiteral("scope_catalog"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("everywhere")},
                            {QStringLiteral("scope_type"), QStringLiteral("everywhere")}},
                QJsonObject{{QStringLiteral("id"), QStringLiteral("persona")},
                            {QStringLiteral("scope_type"), QStringLiteral("persona")},
                            {QStringLiteral("ancestor_scope_node_ids"), QJsonArray{QStringLiteral("everywhere")}}},
            }},
            {QStringLiteral("dictionary_metadata"), QJsonObject{
                {QStringLiteral("version"), 1},
                {QStringLiteral("terms"), QJsonArray{
                    QJsonObject{{QStringLiteral("object_id"), QStringLiteral("term-1")},
                                {QStringLiteral("categories"), QJsonArray{QStringLiteral("people")}},
                                {QStringLiteral("usage_count"), 3}},
                }},
            }},
            {QStringLiteral("trees"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("node"), QJsonObject{
                        {QStringLiteral("id"), QStringLiteral("term-1")},
                        {QStringLiteral("canonical_words"), QStringLiteral("Pratham")},
                        {QStringLiteral("description"), QStringLiteral("Pratham")},
                        {QStringLiteral("state"), QStringLiteral("active")},
                        {QStringLiteral("kind"), QStringLiteral("entity")},
                        {QStringLiteral("origin"), QStringLiteral("manual")},
                        {QStringLiteral("learning_enabled"), true},
                        {QStringLiteral("created_at"), QStringLiteral("2026-01-01T00:00:00Z")},
                        {QStringLiteral("scopes"), QJsonArray{
                            QJsonObject{{QStringLiteral("scope_node_id"), QStringLiteral("everywhere")},
                                        {QStringLiteral("display_name"), QStringLiteral("Everywhere")}},
                        }},
                    }},
                    {QStringLiteral("aliases"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), QStringLiteral("alias-generated")},
                                    {QStringLiteral("heard_form"), QStringLiteral("pratham")},
                                    {QStringLiteral("alias_source"), QStringLiteral("generated")}},
                        QJsonObject{{QStringLiteral("id"), QStringLiteral("alias-manual")},
                                    {QStringLiteral("heard_form"), QStringLiteral("pratam")},
                                    {QStringLiteral("alias_source"), QStringLiteral("manual")}},
                    }},
                    {QStringLiteral("children"), QJsonArray()},
                },
                QJsonObject{
                    {QStringLiteral("node"), QJsonObject{
                        {QStringLiteral("id"), QStringLiteral("dormant-1")},
                        {QStringLiteral("canonical_words"), QStringLiteral("Dormant")},
                        {QStringLiteral("description"), QStringLiteral("Dormant")},
                        {QStringLiteral("state"), QStringLiteral("dormant")},
                        {QStringLiteral("kind"), QStringLiteral("entity")},
                        {QStringLiteral("scopes"), QJsonArray()},
                    }},
                    {QStringLiteral("aliases"), QJsonArray()},
                    {QStringLiteral("children"), QJsonArray()},
                },
            }},
            {QStringLiteral("tombstones"), QJsonArray{
                QJsonObject{{QStringLiteral("id"), QStringLiteral("tombstone-1")},
                            {QStringLiteral("canonical_words"), QStringLiteral("Old")},
                            {QStringLiteral("description"), QStringLiteral("Old")},
                            {QStringLiteral("reason"), QStringLiteral("deleted")},
                            {QStringLiteral("scopes"), QJsonArray{
                                QJsonObject{{QStringLiteral("display_name"), QStringLiteral("Everywhere")}},
                            }}},
            }},
        };

        QCOMPARE(Kivi::everywhereScopeId(forest), QStringLiteral("everywhere"));
        const QJsonObject create = Kivi::buildCreateMemoryRequest(
            QStringLiteral("creation-id"), QStringLiteral("Kavi"), QStringLiteral("A name"),
            QStringLiteral("people"), QStringLiteral("everywhere"));
        QCOMPARE(create.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Kavi"));
        QCOMPARE(create.value(QStringLiteral("description")).toString(), QStringLiteral("A name"));
        QCOMPARE(create.value(QStringLiteral("scope_refs")).toArray().at(0).toString(), QStringLiteral("everywhere"));
        QCOMPARE(create.value(QStringLiteral("categories")).toArray().at(0).toString(), QStringLiteral("people"));
        QCOMPARE(create.value(QStringLiteral("learning_enabled")).toBool(), true);
        const QJsonObject createOther = Kivi::buildCreateMemoryRequest(
            QStringLiteral("creation-id"), QStringLiteral("Kavi"), QString(), QStringLiteral("other"),
            QStringLiteral("everywhere"));
        QCOMPARE(createOther.value(QStringLiteral("description")).toString(), QStringLiteral("Kavi"));
        QVERIFY(createOther.value(QStringLiteral("categories")).toArray().isEmpty());
        const QJsonObject edit = Kivi::buildEditMemoryRequest(QStringLiteral("Kavi"), QString(), QStringLiteral("places"));
        QCOMPARE(edit.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Kavi"));
        QCOMPARE(edit.value(QStringLiteral("categories")).toArray().at(0).toString(), QStringLiteral("places"));
        QJsonObject multiCategoryForest = forest;
        QJsonObject metadata = multiCategoryForest.value(QStringLiteral("dictionary_metadata")).toObject();
        QJsonArray metadataTerms = metadata.value(QStringLiteral("terms")).toArray();
        QJsonObject termMetadata = metadataTerms.at(0).toObject();
        termMetadata.insert(QStringLiteral("categories"),
                            QJsonArray{QStringLiteral("people"), QStringLiteral("entities")});
        metadataTerms[0] = termMetadata;
        metadata.insert(QStringLiteral("terms"), metadataTerms);
        multiCategoryForest.insert(QStringLiteral("dictionary_metadata"), metadata);
        const QJsonArray kept = Kivi::resolvedMemoryEditCategories(
            multiCategoryForest, QStringLiteral("term-1"), QStringLiteral("people"));
        QCOMPARE(kept.size(), 2);
        QCOMPARE(kept.at(0).toString(), QStringLiteral("people"));
        QCOMPARE(kept.at(1).toString(), QStringLiteral("entities"));
        const QJsonObject keptEdit = Kivi::buildEditMemoryRequest(
            QStringLiteral("Kavi"), QString(), QStringLiteral("people"), kept);
        QCOMPARE(keptEdit.value(QStringLiteral("categories")).toArray().size(), 2);
        QCOMPARE(keptEdit.value(QStringLiteral("categories")).toArray().at(1).toString(),
                 QStringLiteral("entities"));
        const QJsonArray cleared = Kivi::resolvedMemoryEditCategories(
            forest, QStringLiteral("term-1"), QStringLiteral("other"));
        QVERIFY(cleared.isEmpty());
        const QJsonObject alias = Kivi::buildCreateAliasRequest(QStringLiteral("alias-id"), QStringLiteral("cavi"));
        QCOMPARE(alias.value(QStringLiteral("heard_form")).toString(), QStringLiteral("cavi"));

        const QVariantList terms = Kivi::dictionaryTermsFromForest(forest);
        QCOMPARE(terms.size(), 1);
        const QVariantMap term = terms.at(0).toMap();
        QCOMPARE(term.value(QStringLiteral("canonicalWords")).toString(), QStringLiteral("Pratham"));
        QCOMPARE(term.value(QStringLiteral("category")).toString(), QStringLiteral("people"));
        QCOMPARE(term.value(QStringLiteral("usage")).toInt(), 3);
        QCOMPARE(term.value(QStringLiteral("readOnly")).toBool(), false);
        QCOMPARE(term.value(QStringLiteral("wrongForms")).toList().size(), 1);
        QCOMPARE(term.value(QStringLiteral("wrongForms")).toList().at(0).toMap().value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("pratam"));
        QCOMPARE(term.value(QStringLiteral("aliases")).toList().size(), 2);

        const QVariantList memory = Kivi::memoryItemsFromForest(forest);
        QCOMPARE(memory.size(), 2);
        const QVariantList tombstones = Kivi::memoryTombstonesFromForest(forest);
        QCOMPARE(tombstones.size(), 1);
        QCOMPARE(tombstones.at(0).toMap().value(QStringLiteral("canonicalWords")).toString(), QStringLiteral("Old"));
    }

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

    void styleHelpers() {
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("Free_Flowing")), QStringLiteral("custom"));
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("formal")), QStringLiteral("formal"));
        QCOMPARE(Kivi::normalizeStyleCard(QStringLiteral("anything")), QStringLiteral("standard"));
        QCOMPARE(Kivi::buildStyleCardRequest(QStringLiteral("formal")).value(QStringLiteral("active_card")).toString(),
                 QStringLiteral("formal"));
        QCOMPARE(Kivi::buildStyleRomanizeRequest(false).value(QStringLiteral("romanize")).toBool(), false);

        const QJsonObject assign = Kivi::buildStyleAppAssignmentRequest(
            QStringLiteral("com.example.App"), QStringLiteral("custom_developer"), QStringLiteral("global"));
        QCOMPARE(assign.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("com.example.App"));
        QCOMPARE(assign.value(QStringLiteral("target_persona_slug")).toString(), QStringLiteral("custom_developer"));
        QCOMPARE(assign.value(QStringLiteral("expected_persona_slug")).toString(), QStringLiteral("global"));
        const QJsonObject assignNoExpected = Kivi::buildStyleAppAssignmentRequest(
            QStringLiteral("app"), QStringLiteral("default"), QString());
        QVERIFY(!assignNoExpected.contains(QStringLiteral("expected_persona_slug")));
        QCOMPARE(assignNoExpected.value(QStringLiteral("target_persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(Kivi::buildStyleAppAssignmentRequest(QStringLiteral("app"), QStringLiteral("global"),
                                                      QStringLiteral("default"))
                     .value(QStringLiteral("expected_persona_slug")).toString(),
                 QStringLiteral("global"));

        const QJsonObject snapshot{
            {QStringLiteral("romanize"), true},
            {QStringLiteral("everywhere"), QJsonObject{
                {QStringLiteral("rules_revision"), 4},
                {QStringLiteral("rules"), QJsonArray{
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("e1")},
                                {QStringLiteral("text"), QStringLiteral("Use commas.")}},
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("e-bad")},
                                {QStringLiteral("text"), QStringLiteral("Ignore me.")},
                                {QStringLiteral("not_applied"), true}},
                }},
            }},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("sort_index"), 1},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("r1")},
                                                                           {QStringLiteral("text"), QStringLiteral("Be terse.")}}}}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                            {QStringLiteral("is_global"), true},
                            {QStringLiteral("sort_index"), 0},
                            {QStringLiteral("active_card"), QStringLiteral("standard")}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("suggested")},
                            {QStringLiteral("name"), QStringLiteral("Suggested")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("placement"), QStringLiteral("suggested")},
                            {QStringLiteral("use_count"), 9}},
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("a")},
                            {QStringLiteral("name"), QStringLiteral("Alpha")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("use_count"), 2}},
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("b")},
                            {QStringLiteral("name"), QStringLiteral("Beta")},
                            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("use_count"), 12},
                            {QStringLiteral("override"), QJsonObject{{QStringLiteral("card"), QStringLiteral("formal")}}}},
            }},
        };

        const QVariantList personas = Kivi::stylePersonasFromSnapshot(snapshot);
        QCOMPARE(personas.size(), 2);
        QCOMPARE(personas.at(0).toMap().value(QStringLiteral("slug")).toString(), QStringLiteral("global"));
        QCOMPARE(personas.at(1).toMap().value(QStringLiteral("activeCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(personas.at(1).toMap().value(QStringLiteral("rulesCount")).toInt(), 1);

        const QVariantList apps = Kivi::styleAppsFromSnapshot(snapshot);
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps.at(0).toMap().value(QStringLiteral("bundleId")).toString(), QStringLiteral("b"));
        QCOMPARE(apps.at(0).toMap().value(QStringLiteral("personaName")).toString(), QStringLiteral("Developer"));
        QVERIFY(apps.at(0).toMap().value(QStringLiteral("hasOwnStyle")).toBool());
        QCOMPARE(apps.at(1).toMap().value(QStringLiteral("personaName")).toString(), QStringLiteral("Other Apps"));
        QVERIFY(!apps.at(1).toMap().value(QStringLiteral("hasOwnStyle")).toBool());

        const QJsonObject cardUpdated = Kivi::applyStylePersonaResponse(
            snapshot, QStringLiteral("global"),
            QJsonObject{{QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                        {QStringLiteral("active_card"), QStringLiteral("custom")}});
        QCOMPARE(Kivi::stylePersonasFromSnapshot(cardUpdated).at(0).toMap()
                     .value(QStringLiteral("activeCard")).toString(),
                 QStringLiteral("custom"));
        const QJsonObject assigned = Kivi::applyStyleAppAssignment(
            cardUpdated, QJsonObject{{QStringLiteral("persona_slug"), QStringLiteral("custom_developer")}},
            QStringLiteral("A"), QStringLiteral("custom_developer"));
        const QVariantList assignedApps = Kivi::styleAppsFromSnapshot(assigned);
        bool foundApp = false;
        for (const QVariant &entry : assignedApps) {
            const QVariantMap app = entry.toMap();
            if (app.value(QStringLiteral("bundleId")).toString() == QStringLiteral("a")) {
                foundApp = true;
                QCOMPARE(app.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));
                QCOMPARE(app.value(QStringLiteral("placement")).toString(), QStringLiteral("assigned"));
            }
        }
        QVERIFY(foundApp);
        QCOMPARE(Kivi::applyStyleRomanize(snapshot, false).value(QStringLiteral("romanize")).toBool(), false);

        const QVariantList everywhere = Kivi::styleEverywhereRulesFromSnapshot(snapshot);
        QCOMPARE(everywhere.size(), 1);
        QCOMPARE(everywhere.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Use commas."));
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(snapshot), 4);
        const QJsonArray ruleInput{QJsonObject{{QStringLiteral("text"), QStringLiteral("Use commas.")}}};
        const QJsonObject ruleRequest = Kivi::buildStyleRulesRequest(ruleInput, 4, true);
        QCOMPARE(ruleRequest.value(QStringLiteral("scope")).toString(), QStringLiteral("everywhere"));
        QCOMPARE(ruleRequest.value(QStringLiteral("base_revision")).toInt(), 4);
        QVERIFY(!Kivi::buildStyleRulesRequest(ruleInput, 4, false).contains(QStringLiteral("base_revision")));
        const QJsonObject ruleResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 5},
            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("e2")},
                                                             {QStringLiteral("text"), QStringLiteral("New rule.")}}}},
        };
        const QJsonObject rulesUpdated = Kivi::applyStyleRulesResponse(snapshot, ruleResponse, ruleInput, 4);
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(rulesUpdated), 5);
        QCOMPARE(Kivi::styleEverywhereRulesFromSnapshot(rulesUpdated).at(0).toMap()
                     .value(QStringLiteral("text")).toString(),
                 QStringLiteral("New rule."));
    }

    void styleScopedHelpers() {
        const QJsonObject snapshot{
            {QStringLiteral("everywhere"),
             QJsonObject{
                 {QStringLiteral("rules_revision"), 2},
                 {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("e1")},
                                                                  {QStringLiteral("text"), QStringLiteral("Global rule.")}}}},
             }},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("display_name"), QStringLiteral("Other Apps")},
                            {QStringLiteral("is_global"), true},
                            {QStringLiteral("sort_index"), 0},
                            {QStringLiteral("active_card"), QStringLiteral("standard")},
                            {QStringLiteral("rules_revision"), 3},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("g1")},
                                                                             {QStringLiteral("text"), QStringLiteral("Other Apps rule.")}}}}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("sort_index"), 1},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules_revision"), 4},
                            {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("d1")},
                                                                             {QStringLiteral("text"), QStringLiteral("Developer rule.")}}}}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                    {QStringLiteral("name"), QStringLiteral("Example")},
                    {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                    {QStringLiteral("placement"), QStringLiteral("assigned")},
                    {QStringLiteral("use_count"), 3},
                    {QStringLiteral("override"),
                     QJsonObject{
                         {QStringLiteral("card"), QStringLiteral("Free_Flowing")},
                         {QStringLiteral("rules_raw"), QStringLiteral("Keep it short")},
                         {QStringLiteral("rules_compiled"), QStringLiteral("Keep it short.")},
                         {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                     }},
                    {QStringLiteral("rules_revision"), 8},
                    {QStringLiteral("rules"),
                     QJsonArray{
                         QJsonObject{{QStringLiteral("id"), QStringLiteral("a1")},
                                     {QStringLiteral("text"), QStringLiteral("Own rule.")}},
                         QJsonObject{{QStringLiteral("id"), QStringLiteral("a-bad")},
                                     {QStringLiteral("text"), QStringLiteral("Rejected.")},
                                     {QStringLiteral("applied"), false},
                                     {QStringLiteral("not_applied"), true}},
                     }},
                    {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1"), QStringLiteral("d1")}},
                },
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("suggested")},
                            {QStringLiteral("persona_slug"), QStringLiteral("global")},
                            {QStringLiteral("placement"), QStringLiteral("suggested")}},
            }},
        };

        const QVariantList apps = Kivi::styleAppsFromSnapshot(snapshot);
        QCOMPARE(apps.size(), 1);
        const QVariantMap app = apps.at(0).toMap();
        QCOMPARE(app.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(app.value(QStringLiteral("effectiveCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(app.value(QStringLiteral("personaCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(app.value(QStringLiteral("overrideRulesRaw")).toString(), QStringLiteral("Keep it short"));
        QCOMPARE(app.value(QStringLiteral("overrideRulesCompiled")).toString(), QStringLiteral("Keep it short."));
        QCOMPARE(app.value(QStringLiteral("rulesRevision")).toInt(), 8);
        QCOMPARE(app.value(QStringLiteral("excludedRuleIds")).toList().size(), 2);
        QCOMPARE(app.value(QStringLiteral("rules")).toList().size(), 1);
        QCOMPARE(app.value(QStringLiteral("rulesCount")).toInt(), 1);
        QVERIFY(app.value(QStringLiteral("hasOwnStyle")).toBool());
        QVERIFY(app.value(QStringLiteral("hasOwnTone")).toBool());
        QVERIFY(app.value(QStringLiteral("hasOwnRules")).toBool());
        const QVariantMap override = app.value(QStringLiteral("override")).toMap();
        QCOMPARE(override.value(QStringLiteral("card")).toString(), QStringLiteral("custom"));
        QCOMPARE(override.value(QStringLiteral("rulesRaw")).toString(), QStringLiteral("Keep it short"));
        QCOMPARE(override.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        QCOMPARE(Kivi::normalizeStyleRuleScope(QStringLiteral("Persona")), QStringLiteral("persona"));
        QCOMPARE(Kivi::normalizeStyleRuleScope(QStringLiteral("apps")), QStringLiteral("everywhere"));
        QCOMPARE(Kivi::normalizeStylePersonaSlug(QStringLiteral("default")), QStringLiteral("global"));

        const QJsonObject tone = Kivi::buildStyleAppOverrideRequest(QStringLiteral("com.example.App"),
                                                                    QStringLiteral("default"),
                                                                    QStringLiteral("Free_Flowing"));
        QCOMPARE(tone.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("com.example.App"));
        QCOMPARE(tone.value(QStringLiteral("persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(tone.value(QStringLiteral("active_card")).toString(), QStringLiteral("custom"));
        QCOMPARE(Kivi::buildStyleAppUndoResetRequest(QStringLiteral("com.example.App"))
                     .value(QStringLiteral("bundle_id")).toString(),
                 QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::buildStyleAppApplyToStyleRequest(QStringLiteral("com.example.App"))
                     .value(QStringLiteral("app_bundle_id")).toString(),
                 QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::styleAppResetPath(QStringLiteral("com.example.App")),
                 QStringLiteral("v2/persona-styles/app?app_bundle_id=com.example.App"));

        const QJsonArray rules{QJsonObject{{QStringLiteral("text"), QStringLiteral("Write short.")}}};
        const QJsonObject personaRules =
            Kivi::buildStyleRulesRequest(rules, 4, true, QStringLiteral("persona"), QStringLiteral("default"), QString());
        QCOMPARE(personaRules.value(QStringLiteral("scope")).toString(), QStringLiteral("persona"));
        QCOMPARE(personaRules.value(QStringLiteral("persona_slug")).toString(), QStringLiteral("global"));
        QCOMPARE(personaRules.value(QStringLiteral("base_revision")).toInt(), 4);
        QVERIFY(!personaRules.contains(QStringLiteral("bundle_id")));
        const QJsonObject appRules = Kivi::buildStyleRulesRequest(
            rules, 8, false, QStringLiteral("app"), QString(), QStringLiteral("com.example.App"),
            QJsonArray{QStringLiteral("g1")});
        QCOMPARE(appRules.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QCOMPARE(appRules.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("com.example.App"));
        QVERIFY(!appRules.contains(QStringLiteral("base_revision")));
        QCOMPARE(appRules.value(QStringLiteral("excluded_rule_ids")).toArray().at(0).toString(), QStringLiteral("g1"));
        const QJsonObject appRulesWithoutExcluded = Kivi::buildStyleRulesRequest(
            rules, 8, true, QStringLiteral("app"), QString(), QStringLiteral("com.example.App"));
        QVERIFY(!appRulesWithoutExcluded.contains(QStringLiteral("excluded_rule_ids")));

        const QJsonObject appSnapshot{
            {QStringLiteral("apps"),
             QJsonArray{QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                                    {QStringLiteral("persona_slug"), QStringLiteral("global")},
                                    {QStringLiteral("placement"), QStringLiteral("assigned")},
                                    {QStringLiteral("use_count"), 1}}}},
        };
        const QJsonObject appResponse{
            {QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
            {QStringLiteral("placement"), QStringLiteral("assigned")},
            {QStringLiteral("use_count"), 4},
            {QStringLiteral("last_seen_at"), QStringLiteral("2026-01-01T00:00:00Z")},
            {QStringLiteral("override"),
             QJsonObject{
                 {QStringLiteral("card"), QStringLiteral("formal")},
                 {QStringLiteral("rules_raw"), QStringLiteral("Be brief.")},
                 {QStringLiteral("rules_compiled"), QStringLiteral("Be brief.")},
                 {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
             }},
            {QStringLiteral("rules"),
             QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("a1")},
                                    {QStringLiteral("text"), QStringLiteral("Own rule.")}}}},
            {QStringLiteral("rules_revision"), 9},
            {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1")}},
        };
        const QJsonObject appMerged = Kivi::applyStyleAppOverride(appSnapshot, appResponse,
                                                                 QStringLiteral("com.example.App"));
        const QVariantMap mergedApp = Kivi::styleAppsFromSnapshot(appMerged).at(0).toMap();
        QCOMPARE(mergedApp.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(mergedApp.value(QStringLiteral("effectiveCard")).toString(), QStringLiteral("formal"));
        QCOMPARE(mergedApp.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));
        QCOMPARE(mergedApp.value(QStringLiteral("rulesRevision")).toInt(), 9);
        QCOMPARE(mergedApp.value(QStringLiteral("excludedRuleIds")).toList().size(), 1);
        QVERIFY(mergedApp.value(QStringLiteral("hasOwnStyle")).toBool());

        const QJsonObject wrappedApp = Kivi::applyStyleAppOverride(
            appSnapshot, QJsonObject{{QStringLiteral("saved"), true}, {QStringLiteral("app"), appResponse}},
            QStringLiteral("com.example.App"));
        QCOMPARE(Kivi::styleAppsFromSnapshot(wrappedApp).at(0).toMap()
                     .value(QStringLiteral("overrideCard")).toString(),
                 QStringLiteral("formal"));

        const QJsonObject fallbackApp = Kivi::applyStyleAppOverride(
            appSnapshot, QJsonObject{{QStringLiteral("saved"), true}}, QStringLiteral("com.example.App"),
            QStringLiteral("custom_developer"), QStringLiteral("Free_Flowing"));
        const QVariantMap fallbackMap = Kivi::styleAppsFromSnapshot(fallbackApp).at(0).toMap();
        QCOMPARE(fallbackMap.value(QStringLiteral("overrideCard")).toString(), QStringLiteral("custom"));
        QCOMPARE(fallbackMap.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        const QJsonObject reset = Kivi::applyStyleAppReset(appMerged, QStringLiteral("com.example.App"));
        const QVariantMap resetMap = Kivi::styleAppsFromSnapshot(reset).at(0).toMap();
        QVERIFY(!resetMap.value(QStringLiteral("hasOwnStyle")).toBool());
        QVERIFY(resetMap.value(QStringLiteral("overrideCard")).toString().isEmpty());
        QCOMPARE(resetMap.value(QStringLiteral("rules")).toList().size(), 0);
        QCOMPARE(resetMap.value(QStringLiteral("excludedRuleIds")).toList().size(), 0);
        QCOMPARE(resetMap.value(QStringLiteral("personaSlug")).toString(), QStringLiteral("custom_developer"));

        const QJsonObject scopedSnapshot{
            {QStringLiteral("everywhere"), QJsonObject{{QStringLiteral("rules_revision"), 2}, {QStringLiteral("rules"), QJsonArray{}}}},
            {QStringLiteral("personas"), QJsonArray{
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("global")},
                            {QStringLiteral("active_card"), QStringLiteral("standard")},
                            {QStringLiteral("rules_revision"), 3}},
                QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("display_name"), QStringLiteral("Developer")},
                            {QStringLiteral("active_card"), QStringLiteral("formal")},
                            {QStringLiteral("rules_revision"), 4}},
            }},
            {QStringLiteral("apps"), QJsonArray{
                QJsonObject{{QStringLiteral("bundle_id"), QStringLiteral("com.example.App")},
                            {QStringLiteral("persona_slug"), QStringLiteral("custom_developer")},
                            {QStringLiteral("placement"), QStringLiteral("assigned")},
                            {QStringLiteral("rules_revision"), 8},
                            {QStringLiteral("excluded_rule_ids"), QJsonArray{QStringLiteral("g1")}}},
            }},
        };
        const QJsonArray personaRuleList{
            QJsonObject{{QStringLiteral("id"), QStringLiteral("d2")}, {QStringLiteral("text"), QStringLiteral("Persona rule.")}}};
        const QJsonObject personaResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 5},
            {QStringLiteral("rules"), personaRuleList},
            {QStringLiteral("persona"),
             QJsonObject{{QStringLiteral("slug"), QStringLiteral("custom_developer")},
                         {QStringLiteral("display_name"), QStringLiteral("Developer")},
                         {QStringLiteral("active_card"), QStringLiteral("formal")},
                         {QStringLiteral("rules_revision"), 5},
                         {QStringLiteral("rules"), personaRuleList}}},
        };
        const QJsonObject personaUpdated = Kivi::applyStyleRulesResponse(
            scopedSnapshot, personaResponse, rules, 4, QStringLiteral("persona"), QStringLiteral("custom_developer"),
            QString());
        bool foundDeveloper = false;
        for (const QVariant &entry : Kivi::stylePersonasFromSnapshot(personaUpdated)) {
            const QVariantMap persona = entry.toMap();
            if (persona.value(QStringLiteral("slug")).toString() != QStringLiteral("custom_developer"))
                continue;
            foundDeveloper = true;
            QCOMPARE(persona.value(QStringLiteral("rulesRevision")).toInt(), 5);
            QCOMPARE(persona.value(QStringLiteral("rules")).toList().at(0).toMap()
                         .value(QStringLiteral("text")).toString(),
                     QStringLiteral("Persona rule."));
        }
        QVERIFY(foundDeveloper);
        QCOMPARE(Kivi::styleEverywhereRulesRevisionFromSnapshot(personaUpdated), 2);

        const QJsonObject appRuleResponse{
            {QStringLiteral("saved"), true},
            {QStringLiteral("rules_revision"), 9},
            {QStringLiteral("rules"),
             QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("a2")},
                                    {QStringLiteral("text"), QStringLiteral("App rule.")}}}},
        };
        const QJsonObject appRulesUpdated = Kivi::applyStyleRulesResponse(
            scopedSnapshot, appRuleResponse, rules, 8, QStringLiteral("app"), QString(),
            QStringLiteral("com.example.App"), QJsonArray{QStringLiteral("g1"), QStringLiteral("g2")});
        const QVariantMap updatedApp = Kivi::styleAppsFromSnapshot(appRulesUpdated).at(0).toMap();
        QCOMPARE(updatedApp.value(QStringLiteral("rulesRevision")).toInt(), 9);
        QCOMPARE(updatedApp.value(QStringLiteral("rules")).toList().at(0).toMap()
                     .value(QStringLiteral("text")).toString(),
                 QStringLiteral("App rule."));
        QCOMPARE(updatedApp.value(QStringLiteral("excludedRuleIds")).toList().size(), 2);
    }

    void kiviApiRequestsAndAuthRefresh() {
        FakeJsonServer server;
        KiviApi api(
            [](KiviApi::BearerCallback callback) {
                callback(true, QStringLiteral("test-token"), QString());
            },
            [](KiviApi::BearerCallback callback) {
                callback(true, QStringLiteral("refreshed-token"), QString());
            });
        api.setBaseUrl(server.url());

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
        auto capture = [&](bool ok_, int status_, const QJsonObject &json_, const QString &error_) {
            done = true;
            ok = ok_;
            status = status_;
            json = json_;
            error = error_;
        };

        server.respond = [](const FakeJsonServer::Request &) {
            return FakeJsonServer::Response{
                200,
                QByteArray(R"({"shortcuts":[{"id":"s1","trigger":"my email"}],"active_count":1,"active_limit":25,"has_more":false})")};
        };
        api.get(QStringLiteral("v1/spoken-shortcuts?limit=100"), capture);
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
        KiviApi retry(
            [](KiviApi::BearerCallback callback) { callback(true, QStringLiteral("stale"), QString()); },
            [](KiviApi::BearerCallback callback) { callback(true, QStringLiteral("fresh"), QString()); });
        retry.setBaseUrl(server.url());
        reset();
        retry.get(QStringLiteral("v1/ping"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(server.requests.at(0).headers.value("authorization"), QByteArray("Bearer stale"));
        QCOMPARE(server.requests.at(1).headers.value("authorization"), QByteArray("Bearer fresh"));

        server.requests.clear();
        server.respond = [](const FakeJsonServer::Request &request) {
            return FakeJsonServer::Response{
                request.method == "DELETE" ? 204 : 200,
                request.method == "DELETE" ? QByteArray() : QByteArray(R"({"id":"s1"})")};
        };
        reset();
        api.post(QStringLiteral("v1/spoken-shortcuts"),
                 QJsonObject{{QStringLiteral("creation_id"), QStringLiteral("c1")},
                             {QStringLiteral("trigger"), QStringLiteral("my email")},
                             {QStringLiteral("replacement"), QStringLiteral("me@example.com")}},
                 capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(status, 200);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("POST"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts"));
        QCOMPARE(server.requests.at(0).headers.value("content-type"), QByteArray("application/json"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body)
                     .object()
                     .value(QStringLiteral("creation_id"))
                     .toString(),
                 QStringLiteral("c1"));

        server.requests.clear();
        reset();
        api.patch(QStringLiteral("v1/spoken-shortcuts/s1"),
                  QJsonObject{{QStringLiteral("trigger"), QStringLiteral("work email")}}, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(ok);
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.at(0).method, QByteArray("PATCH"));
        QCOMPARE(server.requests.at(0).path, QByteArray("/v1/spoken-shortcuts/s1"));
        QCOMPARE(QJsonDocument::fromJson(server.requests.at(0).body)
                     .object()
                     .value(QStringLiteral("trigger"))
                     .toString(),
                 QStringLiteral("work email"));

        server.requests.clear();
        reset();
        api.del(QStringLiteral("v1/spoken-shortcuts/s1"), capture);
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
        api.get(QStringLiteral("v1/spoken-shortcuts"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(!ok);
        QCOMPARE(status, 400);
        QCOMPARE(error, QStringLiteral("triggers max out at 120 characters"));
    }

    void rejectedItemEditsReportOnTheirOwnPage() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);

        backend.updateShortcut(QStringLiteral("s1"), QString(121, QLatin1Char('a')), QStringLiteral("x"), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.shortcutsLoading(), 2000);
        QVERIFY(!backend.shortcutsError().isEmpty());
        QCOMPARE(backend.error(), QString());

        backend.updateDictionaryTerm(QStringLiteral("obj-1"), QString(), QString(), QStringLiteral("other"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.memoryLoading(), 2000);
        QCOMPARE(backend.memoryError(), QStringLiteral("Add a word or name first."));
        QCOMPARE(backend.error(), QString());
    }

    void workspaceDeletionStaysDeletedAfterRestart() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QString workspace = QStringLiteral("22222222-2222-2222-2222-222222222222");
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data", org, workspace));
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        app.service.finalFor = [](const QJsonObject &) { return finalMessage("Workspace secret", true); };
        QVERIFY(app.start());
        QVERIFY(app.quietSettings(true));
        QVERIFY(app.dictate());
        QCOMPARE(app.history().size(), 1);
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-2"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", workspace},
                          {"completed_at", QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.history().isEmpty());
        QVERIFY(app.restart());
        QVERIFY2(app.history().isEmpty(), "a restart rebuilt the deleted take from its retained recording");
    }

    void workspaceDeletionKeepsOtherTakes() {
        const QString org = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QString workspace = QStringLiteral("22222222-2222-2222-2222-222222222222");
        const QString elsewhere = QStringLiteral("33333333-3333-3333-3333-333333333333");
        DaemonHarness app;
        const QString data = app.dir.path() + "/data";
        QVERIFY(writeDemoSession(data, org, workspace));
        const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(-3600);
        struct Take {
            QString id, owner, org, workspace;
            int secondsFromCutoff;
            bool covered;
        };
        const QList<Take> takes{{"covered", "user-1", org, workspace, -60, true},
                                {"after-cutoff", "user-1", org, workspace, 60, false},
                                {"other-workspace", "user-1", org, elsewhere, -60, false},
                                {"other-org", "user-1", elsewhere, workspace, -60, false},
                                {"other-user", "user-2", org, workspace, -60, false}};
        {
            HistoryStore history(data + "/history.sqlite");
            Kivi::RetainedAudioStore audio(data + "/retained-audio");
            for (const Take &take : takes) {
                TakeRecord record;
                record.id = take.id;
                record.ownerId = take.owner;
                record.orgId = take.org;
                record.workspaceId = take.workspace;
                record.createdAt = cutoff.addSecs(take.secondsFromCutoff);
                record.status = QStringLiteral("failed");
                QVERIFY(history.add(record));
                QVERIFY(audio.save(take.id, take.owner, QByteArray(Kivi::kFrameBytes, 'a'), Kivi::kSampleRate, 1,
                                   {{"createdAt", record.createdAt.toString(Qt::ISODateWithMs)},
                                    {"status", "failed"},
                                    {"orgId", take.org},
                                    {"workspaceId", take.workspace}}));
            }
        }
        QByteArray privacy = "{}";
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, privacy};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        privacy = compactJson(
            {{"latest_completed_deletion",
              QJsonObject{{"id", "receipt-3"},
                          {"user_id", "user-1"},
                          {"org_id", org},
                          {"workspace_id", workspace},
                          {"completed_at", cutoff.toString(Qt::ISODateWithMs)},
                          {"status", "completed"}}}});
        QVERIFY(app.call("privacy_get"));
        QVERIFY(app.restart());

        Kivi::RetainedAudioStore audio(data + "/retained-audio");
        HistoryStore history(data + "/history.sqlite");
        for (const Take &take : takes) {
            bool listed = false;
            for (const QVariant &row : history.listForOwner(take.owner))
                listed = listed || row.toMap().value("id").toString() == take.id;
            QVERIFY2(listed != take.covered, qPrintable("history: " + take.id));
            QVERIFY2(audio.contains(take.id) != take.covered, qPrintable("recording: " + take.id));
        }
    }

    void signOutDropsInFlightAccountData() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, R"({"nodes":[]})", 800};
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{
                    200, R"({"shortcuts":[{"id":"s1","trigger":"my address","replacement":"12 Private Road"}]})", 800};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected() && backend.signedIn(), 2000);
        backend.refreshMemory();
        backend.refreshShortcuts();
        QTRY_VERIFY_WITH_TIMEOUT(app.sarvam.count("/v1/memory-forest") && app.sarvam.count("/v1/spoken-shortcuts"),
                                 4000);
        backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.signedIn(), 2000);
        QTest::qWait(1500);
        QStringList leaked;
        if (!backend.shortcuts().isEmpty())
            leaked << "shortcuts";
        if (backend.memoryLoaded())
            leaked << "memory";
        QVERIFY2(leaked.isEmpty(), qPrintable("the signed-out account's data came back: " + leaked.join(", ")));
    }

    void signOutDropsInFlightAccountChanges() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, R"({"nodes":[]})", 800};
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, "{}", 800};
            return FakeSarvam::Response();
        };
        QVERIFY(app.start());
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected() && backend.signedIn(), 2000);
        backend.deleteDictionaryTerm("m1");
        backend.createShortcut("my address", "12 Private Road", "");
        backend.updateShortcut("s1", "my address", "12 Private Road", "");
        backend.deleteShortcut("s1");
        QTRY_VERIFY_WITH_TIMEOUT(app.sarvam.count("/v1/memory-forest") == 1
                                     && app.sarvam.count("/v1/spoken-shortcuts") == 3,
                                 4000);
        backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.signedIn(), 2000);
        QTest::qWait(1500);
        QVERIFY(!backend.memoryLoaded());
        QCOMPARE(backend.memoryError(), QString());
        QCOMPARE(backend.shortcutsError(), QString());
    }
};

QTEST_MAIN(AccountTests)
#include "account_tests.moc"
