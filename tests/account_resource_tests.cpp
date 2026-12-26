// The account's request queue, usage fetches, and what a scope change does to
// pages that were already loaded.

#include <QtTest>

#include "support/fake_account.h"

using namespace support;

namespace {

const QString kAccountChanged = QStringLiteral("Your account changed before Kivi finished this.");

QByteArray pathOnly(const QByteArray &path) {
    const int query = path.indexOf('?');
    return query < 0 ? path : path.left(query);
}

bool accountWrite(const QByteArray &method, const QByteArray &path) {
    if (method == "GET")
        return false;
    return path.startsWith("/v1/spoken-shortcuts") || path.startsWith("/v1/memory-forest")
           || path.startsWith("/v1/privacy-settings") || path.startsWith("/v1/org/")
           || path.startsWith("/v2/persona-styles");
}

int writeCount(const FakeSarvam &sarvam) {
    int found = 0;
    for (const FakeSarvam::Request &request : sarvam.requests) {
        if (accountWrite(request.method, pathOnly(request.path)))
            ++found;
    }
    return found;
}

bool topicHas(const QJsonObject &topic, const QString &text) {
    return QJsonDocument(topic).toJson(QJsonDocument::Compact).contains(text.toUtf8());
}

QJsonObject weeklyUsage() {
    return {{QStringLiteral("allowed"), true},
            {QStringLiteral("disabled"), false},
            {QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("weekly_word_limit"), 100000},
            {QStringLiteral("weekly_billable_word_count"), 4791},
            {QStringLiteral("weekly_words_remaining"), 95209},
            {QStringLiteral("monthly_word_limit"), QJsonValue()},
            {QStringLiteral("billable_word_count"), 12191},
            {QStringLiteral("words_remaining"), QJsonValue()},
            {QStringLiteral("period_end"), QStringLiteral("2027-01-01")}};
}

QJsonObject plainEntitlement() {
    return {{QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), true},
            {QStringLiteral("plan_expires_at"), QStringLiteral("2027-01-10T18:30:00Z")}};
}

QJsonObject grantEntitlement() {
    return {{QStringLiteral("plan"), QStringLiteral("pro")},
            {QStringLiteral("grant_applies_to_session"), false},
            {QStringLiteral("grant"),
             QJsonObject{{QStringLiteral("expires_at"), QStringLiteral("2027-01-10T10:00:00Z")},
                         {QStringLiteral("org_name"), QStringLiteral("Acme")}}}};
}

FakeSarvam::Response jsonResponse(int status, const QJsonObject &body, bool hold = false) {
    return {status, compactJson(body), 0, hold};
}

FakeSarvam::Response jwtFor(const QString &workspace) {
    return jsonResponse(200, {{QStringLiteral("token"),
                               fakeOrgJwt({{QStringLiteral("org_id"), QStringLiteral("org-1")},
                                           {QStringLiteral("workspace_id"), workspace}})},
                              {QStringLiteral("expires_at"), QStringLiteral("2100-01-01T00:00:00Z")}});
}

QByteArray memoryForest(const QString &marker) {
    return compactJson(
        {{QStringLiteral("marker"), marker},
         {QStringLiteral("scope_catalog"),
          QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("scope-all")},
                                 {QStringLiteral("scope_type"), QStringLiteral("everywhere")}}}},
         {QStringLiteral("trees"), QJsonArray()},
         {QStringLiteral("dictionary_metadata"), QJsonObject{{QStringLiteral("terms"), QJsonArray()}}},
         {QStringLiteral("tombstones"), QJsonArray()}});
}

struct Issued {
    QString command;
    std::shared_ptr<Answer> answer;
};

struct SaveScript {
    bool switching = false;
    QString stamp = QStringLiteral("late-secret");
};

bool waitUntil(const std::function<bool()> &ready, int timeoutMs = 4000) {
    for (int elapsed = 0; elapsed <= timeoutMs; elapsed += 20) {
        if (ready())
            return true;
        QTest::qWait(20);
    }
    return ready();
}

QString issueSaves(AccountRig &rig, QList<Issued> *issued) {
    const struct {
        const char *command;
        QJsonObject params;
    } saves[] = {
        {"shortcuts_create",
         {{QStringLiteral("trigger"), QStringLiteral("my address")},
          {QStringLiteral("replacement"), QStringLiteral("12 Private Road")},
          {QStringLiteral("description"), QString()}}},
        {"shortcuts_update",
         {{QStringLiteral("itemId"), QStringLiteral("s1")},
          {QStringLiteral("trigger"), QStringLiteral("my address")},
          {QStringLiteral("replacement"), QStringLiteral("14 Private Road")},
          {QStringLiteral("description"), QString()}}},
        {"shortcuts_delete", {{QStringLiteral("itemId"), QStringLiteral("s1")}}},
        {"memory_create",
         {{QStringLiteral("canonicalWords"), QStringLiteral("Kivi")},
          {QStringLiteral("description"), QStringLiteral("The app")},
          {QStringLiteral("category"), QStringLiteral("technical_terms")}}},
        {"memory_update",
         {{QStringLiteral("itemId"), QStringLiteral("m1")},
          {QStringLiteral("canonicalWords"), QStringLiteral("Kivi")},
          {QStringLiteral("description"), QStringLiteral("Dictation")},
          {QStringLiteral("category"), QStringLiteral("people")}}},
        {"memory_delete", {{QStringLiteral("itemId"), QStringLiteral("m1")}}},
        {"memory_add_alias",
         {{QStringLiteral("ownerId"), QStringLiteral("m1")}, {QStringLiteral("heardForm"), QStringLiteral("keevee")}}},
        {"memory_delete_alias", {{QStringLiteral("itemId"), QStringLiteral("a1")}}},
        {"memory_set_learning",
         {{QStringLiteral("itemId"), QStringLiteral("m1")}, {QStringLiteral("learningEnabled"), false}}},
        {"memory_restore", {{QStringLiteral("itemId"), QStringLiteral("t1")}}},
        {"privacy_set_retention", {{QStringLiteral("enabled"), false}}},
        {"privacy_schedule_deletion", {}},
        {"privacy_cancel_deletion", {}},
        {"privacy_set_org_policy", {{QStringLiteral("enforceZdr"), true}}},
        {"styles_set_romanize", {{QStringLiteral("enabled"), true}}},
        {"styles_set_persona_card",
         {{QStringLiteral("slug"), QStringLiteral("work")}, {QStringLiteral("card"), QStringLiteral("casual")}}},
        {"styles_assign_app",
         {{QStringLiteral("bundleId"), QStringLiteral("firefox")},
          {QStringLiteral("personaSlug"), QStringLiteral("work")},
          {QStringLiteral("expectedPersonaSlug"), QStringLiteral("global")}}},
        {"styles_set_app_tone",
         {{QStringLiteral("bundleId"), QStringLiteral("slack")},
          {QStringLiteral("personaSlug"), QStringLiteral("work")},
          {QStringLiteral("card"), QStringLiteral("verbatim")}}},
        {"styles_reset_app", {{QStringLiteral("bundleId"), QStringLiteral("firefox")}}},
        {"styles_undo_app_reset", {{QStringLiteral("bundleId"), QStringLiteral("firefox")}}},
        {"styles_apply_app_to_style", {{QStringLiteral("bundleId"), QStringLiteral("slack")}}},
        {"styles_save_rules",
         {{QStringLiteral("scope"), QStringLiteral("everywhere")},
          {QStringLiteral("baseRevision"), 2},
          {QStringLiteral("rules"), QJsonArray{QJsonObject{{QStringLiteral("text"), QStringLiteral("Short sentences")}}}}}},
    };
    for (const auto &save : saves) {
        Issued item{QString::fromLatin1(save.command), rig.call(save.command, save.params)};
        if (item.answer->count != 0)
            return item.command + QStringLiteral(" replied before the server: ") + item.answer->error.english();
        issued->append(std::move(item));
    }
    return {};
}

struct ApiResult {
    int calls = 0;
    bool ok = false;
    int status = -1;
    QString error;
};

void remember(ApiResult *result, bool ok, int status, const QString &error) {
    ++result->calls;
    result->ok = ok;
    result->status = status;
    result->error = error;
}

} // namespace

class AccountResourceTests : public QObject {
    Q_OBJECT

private slots:
    void usageGetPublishesThePlan() {
        AccountRig rig;
        QJsonObject entitlement = plainEntitlement();
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/v1/usage")
                return jsonResponse(200, weeklyUsage());
            if (path == "/v1/billing/entitlement")
                return jsonResponse(200, entitlement);
            return fakeKivi(request);
        };
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());

        const int usageBefore = rig.sarvam.count("/v1/usage");
        const int entitlementBefore = rig.sarvam.count("/v1/billing/entitlement");
        const auto read = rig.call("usage_get");
        QTRY_VERIFY(read->ok);
        QCOMPARE(read->count, 1);
        QCOMPARE(rig.sarvam.count("/v1/usage"), usageBefore + 1);
        QCOMPARE(rig.sarvam.count("/v1/billing/entitlement"), entitlementBefore + 1);

        const QJsonObject topic = rig.topic("usage");
        QCOMPARE(topic.value("loaded").toBool(), true);
        QCOMPARE(topic.value("loading").toBool(), false);
        QCOMPARE(topic.value("error").toString(), QString());
        QCOMPARE(topic.value("plan").toString(), QStringLiteral("Pro"));
        QCOMPARE(topic.value("weekly").toBool(), true);
        QCOMPARE(topic.value("hasLimit").toBool(), true);
        QCOMPARE(topic.value("words").toDouble(), 4791.0);
        QCOMPARE(topic.value("limit").toDouble(), 100000.0);
        QCOMPARE(topic.value("usageText").toString(), QStringLiteral("4,791 / 1,00,000 words this week"));
        QCOMPARE(topic.value("tooltip").toString(), QStringLiteral("4,791 of 1,00,000 words this week"));
        QCOMPARE(topic.value("remainingText").toString(), QStringLiteral("95,209 left"));
        QVERIFY(topic.value("hasWeeklyRemaining").toBool());
        QCOMPARE(topic.value("weeklyRemaining").toDouble(), 95209.0);
        QVERIFY(!topic.value("hasWordsRemaining").toBool(true));
        QCOMPARE(topic.value("resetLine").toString(), QStringLiteral("Resets on Monday"));
        QCOMPARE(topic.value("wordsBenefit").toString(), QStringLiteral("1,00,000 / week"));
        QVERIFY(!topic.value("limitReached").toBool());
        QVERIFY(topic.value("capped").toBool());
        QVERIFY(qAbs(topic.value("fraction").toDouble() - 0.04791) < 0.0001);
        QVERIFY(topic.value("licenceText").toString().isEmpty());
        QCOMPARE(read->result.value("usageText").toString(), topic.value("usageText").toString());
        QCOMPARE(read->result.value("plan").toString(), topic.value("plan").toString());

        entitlement = grantEntitlement();
        const auto granted = rig.call("usage_get");
        QTRY_VERIFY(granted->ok);
        const QJsonObject licensed = rig.topic("usage");
        QVERIFY(licensed.value("licenceActive").toBool());
        QCOMPARE(licensed.value("licenceText").toString(), QStringLiteral("Active until 10 Jan 2027"));
        QCOMPARE(licensed.value("licenceNote").toString(),
                 QStringLiteral("This license is on Acme. Switch to it to use Pro."));
        QCOMPARE(licensed.value("grantOrgName").toString(), QStringLiteral("Acme"));
        QVERIFY(!licensed.value("grantAppliesToSession").toBool());
        QCOMPARE(granted->result.value("licenceText").toString(), licensed.value("licenceText").toString());
    }

    void usageGetRetriesAFailedReadOnce() {
        AccountRig rig;
        rig.timings.account.usageRetry = 200;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        QCOMPARE(rig.topic("usage").value("words").toDouble(), 1234.0);

        int usageCalls = 0;
        int entitlementCalls = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/v1/usage") {
                ++usageCalls;
                if (usageCalls == 1)
                    return FakeSarvam::Response{500, R"({"error":"usage down"})"};
                return jsonResponse(200, weeklyUsage());
            }
            if (path == "/v1/billing/entitlement") {
                ++entitlementCalls;
                return jsonResponse(200, plainEntitlement());
            }
            return fakeKivi(request);
        };

        const auto failed = rig.call("usage_get", {{QStringLiteral("retry"), true}});
        QTRY_COMPARE(failed->count, 1);
        QVERIFY(!failed->ok);
        QCOMPARE(failed->error.english(), QStringLiteral("usage down"));
        QCOMPARE(rig.topic("usage").value("error").toString(), QStringLiteral("usage down"));
        QVERIFY(rig.topic("usage").value("loaded").toBool());
        QCOMPARE(rig.topic("usage").value("words").toDouble(), 1234.0);
        QCOMPARE(usageCalls, 1);
        QCOMPARE(entitlementCalls, 1);

        QTRY_VERIFY_WITH_TIMEOUT(usageCalls >= 2, 2000);
        QTRY_COMPARE(rig.topic("usage").value("usageText").toString(),
                     QStringLiteral("4,791 / 1,00,000 words this week"));
        QVERIFY(rig.topic("usage").value("error").toString().isEmpty());
        QCOMPARE(usageCalls, 2);
        QCOMPARE(entitlementCalls, 2);
        QTest::qWait(500);
        QCOMPARE(usageCalls, 2);
        QCOMPARE(failed->count, 1);
    }

    void usageGetDoesNotRetryWithoutTheFlag() {
        AccountRig rig;
        rig.timings.account.usageRetry = 80;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageCalls = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (pathOnly(request.path) == "/v1/usage") {
                ++usageCalls;
                return FakeSarvam::Response{500, R"({"error":"usage down"})"};
            }
            return fakeKivi(request);
        };
        const auto failed = rig.call("usage_get", {{QStringLiteral("retry"), false}});
        QTRY_COMPARE(failed->count, 1);
        QVERIFY(!failed->ok);
        QTest::qWait(300);
        QCOMPARE(usageCalls, 1);
        QCOMPARE(failed->count, 1);
    }

    void usageGetDoesNotRetryWhenOnlyEntitlementFails() {
        AccountRig rig;
        rig.timings.account.usageRetry = 80;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageCalls = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/v1/usage") {
                ++usageCalls;
                return jsonResponse(200, weeklyUsage());
            }
            if (path == "/v1/billing/entitlement")
                return FakeSarvam::Response{500, R"({"error":"no entitlement"})"};
            return fakeKivi(request);
        };
        const auto read = rig.call("usage_get", {{QStringLiteral("retry"), true}});
        QTRY_VERIFY(read->ok);
        QCOMPARE(usageCalls, 1);
        QTest::qWait(300);
        QCOMPARE(usageCalls, 1);
        QCOMPARE(read->count, 1);
    }

    void usageGetRetryIsCancelledByANewerRead() {
        AccountRig rig;
        rig.timings.account.usageRetry = 400;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageCalls = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (pathOnly(request.path) != "/v1/usage")
                return fakeKivi(request);
            ++usageCalls;
            if (usageCalls == 1)
                return FakeSarvam::Response{500, R"({"error":"usage down"})"};
            return jsonResponse(200, weeklyUsage());
        };
        const auto failed = rig.call("usage_get", {{QStringLiteral("retry"), true}});
        QTRY_COMPARE(failed->count, 1);
        const auto newer = rig.call("usage_get", {{QStringLiteral("retry"), false}});
        QTRY_VERIFY(newer->ok);
        QCOMPARE(usageCalls, 2);
        QTest::qWait(800);
        QCOMPARE(usageCalls, 2);
        QCOMPARE(failed->count, 1);
        QCOMPARE(newer->count, 1);
        QCOMPARE(rig.topic("usage").value("usageText").toString(),
                 QStringLiteral("4,791 / 1,00,000 words this week"));
    }

    void usageRetryStopsWhenTheAccountGoesAway() {
        AccountRig rig;
        rig.timings.account.usageRetry = 200;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageCalls = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (pathOnly(request.path) == "/v1/usage") {
                ++usageCalls;
                return FakeSarvam::Response{500, R"({"error":"usage down"})"};
            }
            return fakeKivi(request);
        };
        const auto failed = rig.call("usage_get", {{QStringLiteral("retry"), true}});
        QTRY_COMPARE(failed->count, 1);
        const int before = usageCalls;
        rig.call("sign_out");
        QTest::qWait(500);
        QCOMPARE(usageCalls, before);
        QCOMPARE(failed->count, 1);
        QVERIFY(!rig.topic("usage").value("loaded").toBool());
    }

    void signOutDropsInFlightAccountData() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("late-memory")), 800};
            if (path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{
                    200,
                    compactJson({{QStringLiteral("shortcuts"),
                                  QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("s1")},
                                                         {QStringLiteral("trigger"), QStringLiteral("my address")},
                                                         {QStringLiteral("replacement"), QStringLiteral("12 Private Road")},
                                                         {QStringLiteral("is_active"), true}}}},
                                 {QStringLiteral("active_count"), 1},
                                 {QStringLiteral("active_limit"), 20}}),
                    800};
            return fakeKivi(request);
        };
        const auto memory = rig.call("memory_get");
        const auto shortcuts = rig.call("shortcuts_list");
        QTRY_VERIFY(rig.sarvam.count("/v1/memory-forest") >= 1);
        QTRY_VERIFY(rig.sarvam.count("/v1/spoken-shortcuts") >= 1);
        rig.call("sign_out");
        QTRY_COMPARE(memory->count, 1);
        QTRY_COMPARE(shortcuts->count, 1);
        QVERIFY(!memory->ok);
        QVERIFY(!shortcuts->ok);
        QCOMPARE(memory->error.english(), kAccountChanged);
        QCOMPARE(shortcuts->error.english(), kAccountChanged);
        QTest::qWait(1200);
        QCOMPARE(memory->count, 1);
        QCOMPARE(shortcuts->count, 1);
        QVERIFY(!rig.topic("memory").value("loaded").toBool());
        QVERIFY(rig.topic("shortcuts").value("shortcuts").toArray().isEmpty());
        QVERIFY(!topicHas(rig.topic("memory"), QStringLiteral("late-memory")));
        QVERIFY(!topicHas(rig.topic("shortcuts"), QStringLiteral("12 Private Road")));
    }

    void signOutDropsInFlightAccountChanges() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.method != "GET"
                && (request.path.startsWith("/v1/memory-forest") || request.path.startsWith("/v1/spoken-shortcuts")))
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("late-change")), 800};
            return fakeKivi(request);
        };
        const auto forgotten = rig.call("memory_delete", {{QStringLiteral("itemId"), QStringLiteral("m1")}});
        const auto created = rig.call("shortcuts_create",
                                      {{QStringLiteral("trigger"), QStringLiteral("my address")},
                                       {QStringLiteral("replacement"), QStringLiteral("12 Private Road")}});
        const auto updated = rig.call("shortcuts_update",
                                      {{QStringLiteral("itemId"), QStringLiteral("s1")},
                                       {QStringLiteral("trigger"), QStringLiteral("my address")},
                                       {QStringLiteral("replacement"), QStringLiteral("12 Private Road")}});
        const auto removed = rig.call("shortcuts_delete", {{QStringLiteral("itemId"), QStringLiteral("s1")}});
        QTRY_VERIFY(rig.sarvam.count("/v1/memory-forest", "DELETE") == 1);
        QTRY_VERIFY(rig.sarvam.count("/v1/spoken-shortcuts", "POST")
                        + rig.sarvam.count("/v1/spoken-shortcuts", "PATCH")
                        + rig.sarvam.count("/v1/spoken-shortcuts", "DELETE")
                    >= 1);
        rig.call("sign_out");
        const QList<std::shared_ptr<Answer>> answers{forgotten, created, updated, removed};
        for (const auto &answer : answers)
            QTRY_COMPARE(answer->count, 1);
        for (const auto &answer : answers) {
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(), kAccountChanged);
        }
        QTest::qWait(1200);
        for (const auto &answer : answers)
            QCOMPARE(answer->count, 1);
        QVERIFY(!rig.topic("memory").value("loaded").toBool());
        QCOMPARE(rig.topic("memory").value("error").toString(), QString());
        QCOMPARE(rig.topic("shortcuts").value("error").toString(), QString());
        QVERIFY(!topicHas(rig.topic("memory"), QStringLiteral("late-change")));
        QVERIFY(!topicHas(rig.topic("shortcuts"), QStringLiteral("12 Private Road")));
    }

    void rejectedItemEditsReportOnTheirOwnPage() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto shortcut = rig.call("shortcuts_update",
                                       {{QStringLiteral("itemId"), QStringLiteral("s1")},
                                        {QStringLiteral("trigger"), QString(121, QLatin1Char('a'))},
                                        {QStringLiteral("replacement"), QStringLiteral("x")}});
        QCOMPARE(shortcut->count, 1);
        QVERIFY(!shortcut->ok);
        QCOMPARE(shortcut->error.english(), QStringLiteral("triggers max out at 120 characters"));
        QCOMPARE(rig.notices.current, QString());
        QCOMPARE(rig.topic("shortcuts").value("error").toString(), QString());
        QVERIFY(!rig.topic("shortcuts").value("loading").toBool());

        const auto memory = rig.call("memory_update",
                                     {{QStringLiteral("itemId"), QStringLiteral("obj-1")},
                                      {QStringLiteral("canonicalWords"), QString()},
                                      {QStringLiteral("category"), QStringLiteral("other")}});
        QCOMPARE(memory->count, 1);
        QVERIFY(!memory->ok);
        QCOMPARE(memory->error.english(), QStringLiteral("Add a word or name first."));
        QCOMPARE(rig.notices.current, QString());
        QCOMPARE(rig.topic("memory").value("error").toString(), QString());
        QCOMPARE(rig.topic("usage").value("error").toString(), QString());
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts", "PATCH"), 0);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "PATCH"), 0);
    }

    void everySaveRepliesOnceWhenSignOutOvertakesIt() {
        AccountRig rig;
        QList<Issued> issued;
        const auto script = std::make_shared<SaveScript>();
        const QString prepared = prepareSaves(rig, &issued, script);
        QVERIFY2(prepared.isEmpty(), qPrintable(prepared));
        QTRY_COMPARE(writeCount(rig.sarvam), 4);
        QTest::qWait(150);
        QCOMPARE(writeCount(rig.sarvam), 4);

        rig.call("sign_out");
        for (const Issued &item : issued)
            QTRY_COMPARE(item.answer->count, 1);
        for (const Issued &item : issued) {
            QVERIFY2(!item.answer->ok, qPrintable(item.command));
            QCOMPARE(item.answer->error.english(), kAccountChanged);
        }
        QTest::qWait(2000);
        for (const Issued &item : issued)
            QCOMPARE(item.answer->count, 1);
        QVERIFY(!rig.account->scope());
        QVERIFY(!rig.topic("memory").value("loaded").toBool());
        QVERIFY(!rig.topic("shortcuts").value("loaded").toBool());
        QVERIFY(!rig.topic("privacy").value("loaded").toBool());
        QVERIFY(!rig.topic("styles").value("loaded").toBool());
        QVERIFY(!rig.topic("usage").value("loaded").toBool());
        QVERIFY(!topicHas(rig.topic("memory"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("shortcuts"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("styles"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("privacy"), QStringLiteral("late-secret")));
    }

    void everySaveRepliesOnceWhenWorkspaceChangeOvertakesIt() {
        AccountRig rig;
        QList<Issued> issued;
        const auto script = std::make_shared<SaveScript>();
        installHeldSaves(rig, script);
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const QString pages = loadPages(rig);
        QVERIFY2(pages.isEmpty(), qPrintable(pages));
        const QString early = issueSaves(rig, &issued);
        QVERIFY2(early.isEmpty(), qPrintable(early));
        QTRY_COMPARE(writeCount(rig.sarvam), 4);

        script->switching = true;
        script->stamp = QStringLiteral("workspace-2");
        const QString refreshed = refresh(rig);
        QVERIFY2(refreshed.isEmpty(), qPrintable(refreshed));
        QCOMPARE(rig.account->scope()->workspaceId, QStringLiteral("workspace-2"));
        for (const Issued &item : issued)
            QTRY_COMPARE(item.answer->count, 1);
        for (const Issued &item : issued) {
            QVERIFY2(!item.answer->ok, qPrintable(item.command));
            QCOMPARE(item.answer->error.english(), kAccountChanged);
        }
        QTRY_COMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                     QStringLiteral("workspace-2"));
        QTest::qWait(2000);
        for (const Issued &item : issued)
            QCOMPARE(item.answer->count, 1);
        QCOMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                 QStringLiteral("workspace-2"));
        QVERIFY(!topicHas(rig.topic("memory"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("shortcuts"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("styles"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("privacy"), QStringLiteral("late-secret")));
        QVERIFY(!topicHas(rig.topic("usage"), QStringLiteral("late-secret")));
    }

    void workspaceChangeReloadsLoadedPages() {
        AccountRig rig;
        bool switched = false;
        int styleGets = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            const QString workspace = switched ? QStringLiteral("workspace-2") : QStringLiteral("workspace-1");
            if (path == "/api/v2/auth/jwt")
                return jwtFor(workspace);
            if (path == "/v1/usage")
                return jsonResponse(200, {{QStringLiteral("allowed"), true},
                                           {QStringLiteral("plan"), QStringLiteral("pro")},
                                           {QStringLiteral("weekly_word_limit"), 1000},
                                           {QStringLiteral("weekly_billable_word_count"), switched ? 9 : 100},
                                           {QStringLiteral("weekly_words_remaining"), switched ? 991 : 900}});
            if (path == "/v1/billing/entitlement")
                return jsonResponse(200, {{QStringLiteral("plan"), QStringLiteral("pro")}});
            if (path == "/v1/privacy-settings")
                return jsonResponse(200, {{QStringLiteral("privacy_mode"), false},
                                           {QStringLiteral("data_retention_enabled"), !switched},
                                           {QStringLiteral("enforced_by_org"), false},
                                           {QStringLiteral("org_policy"),
                                            QJsonObject{{QStringLiteral("org_id"), QStringLiteral("org-1")}}}});
            if (path.startsWith("/v1/spoken-shortcuts"))
                return jsonResponse(200, {{QStringLiteral("shortcuts"),
                                           QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("s1")},
                                                                  {QStringLiteral("trigger"), workspace},
                                                                  {QStringLiteral("replacement"), QStringLiteral("x")},
                                                                  {QStringLiteral("is_active"), true}}}},
                                          {QStringLiteral("active_count"), 1},
                                          {QStringLiteral("active_limit"), 20}});
            if (path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, memoryForest(workspace)};
            if (path.startsWith("/v2/persona-styles") && request.method == "GET") {
                ++styleGets;
                if (styleGets == 1)
                    return FakeSarvam::Response{200, R"({"romanize":false})", 1500};
                return jsonResponse(200, {{QStringLiteral("romanize"), switched}});
            }
            return fakeKivi(request);
        };
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        rig.call("memory_get");
        rig.call("shortcuts_list");
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        QTRY_VERIFY(rig.topic("privacy").value("loaded").toBool());
        QTRY_VERIFY(rig.topic("memory").value("loaded").toBool());
        QTRY_VERIFY(rig.topic("shortcuts").value("loaded").toBool());
        QCOMPARE(rig.topic("usage").value("words").toDouble(), 100.0);
        QCOMPARE(rig.topic("shortcuts").value("shortcuts").toArray().at(0).toObject().value("trigger").toString(),
                 QStringLiteral("workspace-1"));
        QVERIFY(rig.topic("privacy").value("state").toObject().value("dataRetentionEnabled").toBool());
        QCOMPARE(rig.sarvam.count("/v2/persona-styles"), 0);

        const auto styles = rig.call("styles_get");
        QTRY_COMPARE(rig.sarvam.count("/v2/persona-styles"), 1);
        QCOMPARE(styles->count, 0);

        const int usageBefore = rig.sarvam.count("/v1/usage");
        const int privacyBefore = rig.sarvam.count("/v1/privacy-settings", "GET");
        const int memoryBefore = rig.sarvam.count("/v1/memory-forest");
        const int shortcutsBefore = rig.sarvam.count("/v1/spoken-shortcuts");
        const int stylesBefore = rig.sarvam.count("/v2/persona-styles");
        switched = true;
        const QString refreshed = refresh(rig);
        QVERIFY2(refreshed.isEmpty(), qPrintable(refreshed));
        QCOMPARE(rig.account->scope()->workspaceId, QStringLiteral("workspace-2"));
        QCOMPARE(rig.take.scopeChanges, 1);

        QTRY_VERIFY(rig.sarvam.count("/v1/usage") > usageBefore);
        QTRY_VERIFY(rig.sarvam.count("/v1/privacy-settings", "GET") > privacyBefore);
        QTRY_VERIFY(rig.sarvam.count("/v1/memory-forest") > memoryBefore);
        QTRY_VERIFY(rig.sarvam.count("/v1/spoken-shortcuts") > shortcutsBefore);
        QTRY_VERIFY(rig.sarvam.count("/v2/persona-styles") > stylesBefore);
        QTRY_COMPARE(rig.topic("usage").value("words").toDouble(), 9.0);
        QTRY_COMPARE(rig.topic("shortcuts").value("shortcuts").toArray().at(0).toObject().value("trigger").toString(),
                     QStringLiteral("workspace-2"));
        QTRY_COMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                     QStringLiteral("workspace-2"));
        QTRY_VERIFY(!rig.topic("privacy").value("state").toObject().value("dataRetentionEnabled").toBool());
        QTRY_COMPARE(styles->count, 1);
        QVERIFY(!styles->ok);
        QCOMPARE(styles->error.english(), kAccountChanged);
        QTRY_VERIFY(rig.topic("styles").value("loaded").toBool());
        QVERIFY(rig.topic("styles").value("snapshot").toObject().value("romanize").toBool());
        QTest::qWait(2000);
        QCOMPARE(styles->count, 1);
        QCOMPARE(rig.topic("usage").value("words").toDouble(), 9.0);
        QCOMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                 QStringLiteral("workspace-2"));
    }

    void successfulRefreshClearsAConflictError() {
        AccountRig rig;
        int styleGets = 0;
        bool holdRefresh = false;
        const QByteArray refreshed = compactJson({{QStringLiteral("romanize"), true},
                                                   {QStringLiteral("refreshed"), true}});
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/v2/persona-styles" && request.method == "GET") {
                ++styleGets;
                if (holdRefresh)
                    return FakeSarvam::Response{200, refreshed, 0, true};
                return FakeSarvam::Response{200, refreshed};
            }
            if (path == "/v2/persona-styles/apps/assignment")
                return FakeSarvam::Response{409, R"({"error":"app_assignment_changed"})"};
            return fakeKivi(request);
        };
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto loaded = rig.call("styles_get");
        QTRY_VERIFY(loaded->ok);
        QCOMPARE(styleGets, 1);
        QCOMPARE(rig.topic("styles").value("error").toString(), QString());

        holdRefresh = true;
        const auto moved = rig.call("styles_assign_app",
                                    {{QStringLiteral("bundleId"), QStringLiteral("firefox")},
                                     {QStringLiteral("personaSlug"), QStringLiteral("work")},
                                     {QStringLiteral("expectedPersonaSlug"), QStringLiteral("global")}});
        QTRY_COMPARE(moved->count, 1);
        QVERIFY(!moved->ok);
        QCOMPARE(moved->error.english(),
                 QStringLiteral("This app's style changed on another device, so Kivi refreshed it. Try again."));
        QTRY_COMPARE(styleGets, 2);
        QCOMPARE(rig.topic("styles").value("error").toString(), moved->error.english());
        QVERIFY(rig.topic("styles").value("loading").toBool());

        holdRefresh = false;
        rig.sarvam.release();
        QTRY_COMPARE(rig.topic("styles").value("error").toString(), QString());
        QVERIFY(rig.topic("styles").value("loaded").toBool());
        QVERIFY(!rig.topic("styles").value("loading").toBool());
        QVERIFY(rig.topic("styles").value("snapshot").toObject().value("refreshed").toBool());
        QCOMPARE(moved->count, 1);
    }

    void queuedSuccessClearsAnEarlierError() {
        AccountRig rig;
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path.startsWith("/v1/memory-forest") && request.method == "GET")
                return FakeSarvam::Response{500, R"({"error":"memory down"})", 0, true};
            if (path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("saved"))};
            return fakeKivi(request);
        };
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto load = rig.call("memory_get");
        QTRY_COMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);
        const auto save = rig.call("memory_delete", {{QStringLiteral("itemId"), QStringLiteral("m1")}});
        QCOMPARE(save->count, 0);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "DELETE"), 0);

        rig.sarvam.release();
        QTRY_COMPARE(load->count, 1);
        QVERIFY(!load->ok);
        QCOMPARE(load->error.english(), QStringLiteral("memory down"));
        QTRY_VERIFY(save->ok);
        QCOMPARE(save->count, 1);
        QCOMPARE(rig.topic("memory").value("error").toString(), QString());
        QVERIFY(rig.topic("memory").value("loaded").toBool());
        QCOMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                 QStringLiteral("saved"));
    }

    void slowLoadDoesNotUndoALaterSave() {
        AccountRig rig;
        bool releaseLoad = false;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path.startsWith("/v1/memory-forest") && request.method == "GET" && !releaseLoad)
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("stale")), 0, true};
            if (path.startsWith("/v1/memory-forest") && request.method != "GET")
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("saved"))};
            if (path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, memoryForest(QStringLiteral("saved"))};
            return fakeKivi(request);
        };
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto load = rig.call("memory_get");
        QTRY_COMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);
        const auto save = rig.call("memory_delete", {{QStringLiteral("itemId"), QStringLiteral("m1")}});
        QTest::qWait(200);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "DELETE"), 0);
        QCOMPARE(save->count, 0);
        QCOMPARE(load->count, 0);

        releaseLoad = true;
        rig.sarvam.release();
        QTRY_VERIFY(load->ok);
        QTRY_VERIFY(save->ok);
        QCOMPARE(load->count, 1);
        QCOMPARE(save->count, 1);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "DELETE"), 1);
        QCOMPARE(rig.topic("memory").value("forest").toObject().value("marker").toString(),
                 QStringLiteral("saved"));
        QVERIFY(rig.topic("memory").value("loaded").toBool());
    }

    void getRetriesOnceAfter401() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageHits = 0;
        int jwtHits = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/api/v2/auth/jwt") {
                ++jwtHits;
                return jwtFor(QStringLiteral("workspace-1"));
            }
            if (path == "/v1/usage") {
                ++usageHits;
                if (usageHits == 1)
                    return FakeSarvam::Response{401, R"({"error":"unauthorized"})"};
                return jsonResponse(200, {{QStringLiteral("allowed"), true}, {QStringLiteral("plan"), QStringLiteral("pro")}});
            }
            return fakeKivi(request);
        };
        ApiResult result;
        rig.account->get(QStringLiteral("v1/usage"), rig.account.get(),
                         [&](bool ok, int status, const QJsonObject &, const QString &error) {
                             remember(&result, ok, status, error);
                         });
        QTRY_COMPARE(result.calls, 1);
        QVERIFY(result.ok);
        QCOMPARE(result.status, 200);
        QCOMPARE(usageHits, 2);
        QCOMPARE(jwtHits, 1);
        QByteArray firstBearer;
        QByteArray secondBearer;
        for (const FakeSarvam::Request &request : rig.sarvam.requests) {
            if (pathOnly(request.path) != "/v1/usage")
                continue;
            if (firstBearer.isEmpty())
                firstBearer = request.headers.value("authorization");
            else
                secondBearer = request.headers.value("authorization");
        }
        QCOMPARE(firstBearer, QByteArray("Bearer org-jwt"));
        QVERIFY(secondBearer.startsWith("Bearer e30."));
        QVERIFY(secondBearer != firstBearer);
    }

    void getDoesNotRefreshTwiceWhenTheRetryIs401() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int usageHits = 0;
        int jwtHits = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/api/v2/auth/jwt") {
                ++jwtHits;
                return jwtFor(QStringLiteral("workspace-1"));
            }
            if (path == "/v1/usage") {
                ++usageHits;
                return FakeSarvam::Response{401, R"({"error":"unauthorized"})"};
            }
            return fakeKivi(request);
        };
        ApiResult result;
        rig.account->get(QStringLiteral("v1/usage"), rig.account.get(),
                         [&](bool ok, int status, const QJsonObject &, const QString &error) {
                             remember(&result, ok, status, error);
                         });
        QTRY_COMPARE(result.calls, 1);
        QVERIFY(!result.ok);
        QCOMPARE(result.status, 401);
        QCOMPARE(usageHits, 2);
        QCOMPARE(jwtHits, 1);
        QTest::qWait(200);
        QCOMPARE(result.calls, 1);
        QCOMPARE(usageHits, 2);
        QCOMPARE(jwtHits, 1);
    }

    void postRetriesOnceAfter401() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic("usage").value("loaded").toBool());
        int editHits = 0;
        int jwtHits = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/api/v2/auth/jwt") {
                ++jwtHits;
                return jwtFor(QStringLiteral("workspace-1"));
            }
            if (path == "/v1/edit") {
                ++editHits;
                if (editHits == 1)
                    return FakeSarvam::Response{401, R"({"error":"unauthorized"})"};
                return jsonResponse(200, {{QStringLiteral("text"), QStringLiteral("edited words")}});
            }
            return fakeKivi(request);
        };
        ApiResult result;
        rig.account->post(QStringLiteral("v1/edit"), {{QStringLiteral("text"), QStringLiteral("words")}},
                          rig.account.get(),
                          [&](bool ok, int status, const QJsonObject &, const QString &error) {
                              remember(&result, ok, status, error);
                          });
        QTRY_COMPARE(result.calls, 1);
        QVERIFY(result.ok);
        QCOMPARE(result.status, 200);
        QCOMPARE(editHits, 2);
        QCOMPARE(jwtHits, 1);
        QCOMPARE(rig.sarvam.count("/v1/edit", "POST"), 2);
    }

    void getReportsStatusZeroWhenNothingAnswers() {
        AccountRig rig;
        rig.timings.account.request = 2000;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY_WITH_TIMEOUT(rig.topic("usage").value("loaded").toBool(), 4000);

        ApiResult refused;
        rig.account->get(QStringLiteral("http://127.0.0.1:9/v1/usage"), rig.account.get(),
                         [&](bool ok, int status, const QJsonObject &, const QString &error) {
                             remember(&refused, ok, status, error);
                         });
        QTRY_COMPARE(refused.calls, 1);
        QVERIFY(!refused.ok);
        QCOMPARE(refused.status, 0);
        QVERIFY(!refused.error.isEmpty());
        QTest::qWait(200);
        QCOMPARE(refused.calls, 1);

        int previewHits = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (pathOnly(request.path) == "/v1/format-preview") {
                ++previewHits;
                return FakeSarvam::Response{200, "{}", 0, true};
            }
            return fakeKivi(request);
        };
        ApiResult silent;
        rig.account->get(QStringLiteral("v1/format-preview"), rig.account.get(),
                         [&](bool ok, int status, const QJsonObject &, const QString &error) {
                             remember(&silent, ok, status, error);
                         });
        QTRY_COMPARE_WITH_TIMEOUT(silent.calls, 1, 3000);
        QVERIFY(!silent.ok);
        QCOMPARE(silent.status, 0);
        QCOMPARE(previewHits, 1);
        QTest::qWait(200);
        QCOMPARE(silent.calls, 1);
        QCOMPARE(previewHits, 1);
    }

private:
    static QString refresh(AccountRig &rig) {
        bool done = false;
        bool ok = false;
        QString error;
        rig.account->refreshBearer(rig.account.get(), [&](bool success, const QString &, const QString &why) {
            done = true;
            ok = success;
            error = why;
        });
        if (!waitUntil([&] { return done; }))
            return QStringLiteral("refresh did not finish");
        return ok ? QString() : error;
    }

    static QString loadPages(AccountRig &rig) {
        rig.call("memory_get");
        rig.call("shortcuts_list");
        rig.call("styles_get");
        const bool ready = waitUntil([&] {
            return rig.topic("usage").value("loaded").toBool() && rig.topic("privacy").value("loaded").toBool()
                   && rig.topic("memory").value("loaded").toBool() && rig.topic("shortcuts").value("loaded").toBool()
                   && rig.topic("styles").value("loaded").toBool();
        });
        return ready ? QString() : QStringLiteral("pages did not load");
    }

    static void installHeldSaves(AccountRig &rig, const std::shared_ptr<SaveScript> &script) {
        rig.sarvam.respond = [script](const FakeSarvam::Request &request) {
            const QByteArray path = pathOnly(request.path);
            if (path == "/api/v2/auth/jwt")
                return jwtFor(script->switching ? QStringLiteral("workspace-2") : QStringLiteral("workspace-1"));
            if (accountWrite(request.method, path))
                return FakeSarvam::Response{200, memoryForest(script->stamp), 1500};
            if (path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, memoryForest(script->stamp)};
            return fakeKivi(request);
        };
    }

    static QString prepareSaves(AccountRig &rig, QList<Issued> *issued, const std::shared_ptr<SaveScript> &script) {
        installHeldSaves(rig, script);
        if (!rig.seedSession() || !rig.start())
            return QStringLiteral("could not start");
        const QString pages = loadPages(rig);
        if (!pages.isEmpty())
            return pages;
        return issueSaves(rig, issued);
    }
};

QTEST_GUILESS_MAIN(AccountResourceTests)
#include "account_resource_tests.moc"
