// The request builders and parsers of what the account keeps: usage, memory
// and styles.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include "account/memory.h"
#include "account/styles.h"
#include "account/usage.h"

class AccountHelperTests : public QObject {
    Q_OBJECT

private slots:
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
};

QTEST_GUILESS_MAIN(AccountHelperTests)
#include "account_helpers_tests.moc"
