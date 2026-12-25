// Styles commands against the account module: the request, the reply, the
// styles topic, and what a refusal or a late reply is allowed to change.

#include <QtTest>

#include "support/fake_account.h"

#include <QJsonDocument>

using namespace support;

namespace {

const char *const kSignIn = "Sign in to manage styles.";
const char *const kLoading = "Styles are still loading. Try again.";
const char *const kMissingStyle = "Missing style id.";
const char *const kMissingAssignment = "Missing app assignment.";
const char *const kMissingApp = "Missing app id.";
const char *const kMoved = "This app's style changed on another device, so Kivi refreshed it. Try again.";
const char *const kRulesMoved = "These rules changed on another device, so Kivi refreshed them. Try again.";
const char *const kToneFailed = "Kivi could not save this app's tone.";
const char *const kRulesFailed = "Kivi could not save these rules.";
const char *const kUndoExpired = "This reset can no longer be undone.";

QJsonObject bodyOf(const FakeSarvam::Request &request) {
    return QJsonDocument::fromJson(request.body).object();
}

int countExact(const AccountRig &rig, const QByteArray &method, const QByteArray &path) {
    int found = 0;
    for (const FakeSarvam::Request &request : rig.sarvam.requests)
        if (request.method == method && request.path == path)
            ++found;
    return found;
}

FakeSarvam::Request lastExact(const AccountRig &rig, const QByteArray &method, const QByteArray &path) {
    FakeSarvam::Request found;
    for (const FakeSarvam::Request &request : rig.sarvam.requests)
        if (request.method == method && request.path == path)
            found = request;
    return found;
}

bool answered(const std::shared_ptr<Answer> &answer, int count = 1) {
    return QTest::qWaitFor([&] { return answer->count >= count; }, 5000);
}

bool settled(const AccountRig &rig) {
    return QTest::qWaitFor([&] { return !rig.topic("styles").value(QStringLiteral("loading")).toBool(); }, 5000);
}

bool refreshHeld(AccountRig &rig) {
    return QTest::qWaitFor([&] { return !rig.sarvam.held.isEmpty(); }, 5000);
}

QJsonObject stylesOf(const AccountRig &rig) {
    return rig.topic("styles").value(QStringLiteral("snapshot")).toObject();
}

// A stand-in that can hold or replace one styles reply without touching the
// rest of fakeKivi.
struct StylesHttp {
    AccountRig rig;
    std::function<std::optional<FakeSarvam::Response>(const FakeSarvam::Request &)> override;

    StylesHttp() {
        rig.sarvam.respond = [this](const FakeSarvam::Request &request) {
            if (override) {
                if (const std::optional<FakeSarvam::Response> custom = override(request))
                    return *custom;
            }
            return fakeKivi(request);
        };
    }

    bool open() { return rig.seedSession() && rig.start() && rig.account->scope().has_value(); }

    std::shared_ptr<Answer> call(const QString &command, const QJsonObject &request = {}) {
        return rig.call(command, request);
    }

    bool load() {
        const auto answer = call("styles_get");
        return answered(answer) && answer->ok && settled(rig);
    }
};

FakeSarvam::Response jsonReply(int status, const QJsonObject &body, bool hold = false) {
    return FakeSarvam::Response{status, QJsonDocument(body).toJson(QJsonDocument::Compact), 0, hold};
}

} // namespace

class AccountStylesTests : public QObject {
    Q_OBJECT

private slots:
    void signedOutRefusesEveryCommand();
    void aChangeBeforeTheReadIsRefused();
    void missingFieldsAreRefusedBeforeARequest();
    void eachCommandMatchesTheOldRequestAndReply();
    void aServerRefusalIsTheServerTextAndDoesNotReload();
    void aFailedReadKeepsStylesUnloaded();
    void assignmentChangedRefreshesWithoutApplying();
    void rulesChangedAdoptsTheServerCopyOrRefreshes();
    void toneRefusalAndANullPage();
    void undoExpiryAndAnIncompleteReply();
    void undoOfTheSameAppIsForgotten();
    void twoSavesAreEachAnsweredOnce();
    void aSlowReadNeverUndoesALaterSave();
    void signOutAnswersASaveThatIsStillWaiting();
    void aSuccessfulRefreshClearsTheConflictError();
};

void AccountStylesTests::signedOutRefusesEveryCommand() {
    AccountRig rig;
    QVERIFY(rig.start());
    QVERIFY(!rig.account->scope());

    const QList<QPair<QString, QJsonObject>> commands{
        {"styles_get", {}},
        {"styles_set_romanize", {{"enabled", true}}},
        {"styles_set_persona_card", {{"slug", "work"}, {"card", "formal"}}},
        {"styles_assign_app", {{"bundleId", "firefox"}, {"personaSlug", "work"}}},
        {"styles_set_app_tone", {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "formal"}}},
        {"styles_reset_app", {{"bundleId", "firefox"}}},
        {"styles_undo_app_reset", {{"bundleId", "firefox"}}},
        {"styles_apply_app_to_style", {{"bundleId", "slack"}}},
        {"styles_save_rules", {{"scope", "everywhere"}, {"rules", QJsonArray{QJsonObject{{"text", "Short"}}}}}},
    };
    for (const auto &command : commands) {
        const auto answer = rig.call(command.first, command.second);
        QCOMPARE(answer->count, 1);
        QVERIFY(!answer->ok);
        QCOMPARE(answer->error.english(), QString(kSignIn));
        QVERIFY(answer->result.isEmpty());
    }
    QCOMPARE(rig.sarvam.count("/v2/persona-styles"), 0);
    QVERIFY(!rig.topic("styles").value(QStringLiteral("loaded")).toBool());
}

void AccountStylesTests::aChangeBeforeTheReadIsRefused() {
    StylesHttp http;
    QVERIFY(http.open());
    const QStringList commands{"styles_set_romanize", "styles_set_persona_card", "styles_assign_app",
                               "styles_set_app_tone", "styles_reset_app", "styles_undo_app_reset",
                               "styles_apply_app_to_style", "styles_save_rules"};
    for (const QString &command : commands) {
        const auto answer = http.call(command, {{"enabled", true},
                                                 {"slug", "work"},
                                                 {"card", "formal"},
                                                 {"bundleId", "firefox"},
                                                 {"personaSlug", "work"},
                                                 {"scope", "everywhere"}});
        QCOMPARE(answer->count, 1);
        QVERIFY(!answer->ok);
        QCOMPARE(answer->error.english(), QString(kLoading));
    }
    QCOMPARE(http.rig.sarvam.count("/v2/persona-styles"), 0);
}

void AccountStylesTests::missingFieldsAreRefusedBeforeARequest() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const int before = http.rig.sarvam.requests.size();

    const auto card = http.call("styles_set_persona_card", {{"card", "formal"}});
    QCOMPARE(card->count, 1);
    QVERIFY(!card->ok);
    QCOMPARE(card->error.english(), QString(kMissingStyle));

    const auto assign = http.call("styles_assign_app", {{"bundleId", "firefox"}});
    QCOMPARE(assign->error.english(), QString(kMissingAssignment));
    const auto assignSlug = http.call("styles_assign_app", {{"personaSlug", "work"}});
    QCOMPARE(assignSlug->error.english(), QString(kMissingAssignment));

    const auto tone = http.call("styles_set_app_tone", {{"bundleId", "slack"}});
    QCOMPARE(tone->error.english(), QString(kMissingAssignment));

    for (const char *command : {"styles_reset_app", "styles_undo_app_reset", "styles_apply_app_to_style"}) {
        const auto answer = http.call(QLatin1String(command));
        QCOMPARE(answer->count, 1);
        QVERIFY(!answer->ok);
        QCOMPARE(answer->error.english(), QString(kMissingApp));
    }

    const auto personaRules = http.call("styles_save_rules", {{"scope", " persona "}});
    QCOMPARE(personaRules->error.english(), QString(kMissingStyle));
    const auto appRules = http.call("styles_save_rules", {{"scope", "app"}, {"scopeBundleId", "  "}});
    QCOMPARE(appRules->error.english(), QString(kMissingApp));

    QCOMPARE(http.rig.sarvam.requests.size(), before);
}

void AccountStylesTests::eachCommandMatchesTheOldRequestAndReply() {
    StylesHttp http;
    QVERIFY(http.open());

    const auto read = http.call("styles_get");
    QVERIFY(answered(read));
    QVERIFY(read->ok);
    QCOMPARE(read->count, 1);
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), 1);
    QVERIFY(lastExact(http.rig, "GET", "/v2/persona-styles").body.isEmpty());
    QCOMPARE(read->result, stylesOf(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), false);
    const QJsonObject topic = http.rig.topic("styles");
    QCOMPARE(topic.value(QStringLiteral("loaded")).toBool(), true);
    QCOMPARE(topic.value(QStringLiteral("loading")).toBool(), false);
    QCOMPARE(topic.value(QStringLiteral("error")).toString(), QString());
    QCOMPARE(topic.value(QStringLiteral("undoResetBundleId")).toString(), QString());
    QCOMPARE(topic.value(QStringLiteral("undoResetAvailable")).toBool(), false);

    const auto romanize = http.call("styles_set_romanize", {{"enabled", true}});
    QVERIFY(answered(romanize));
    QVERIFY(romanize->ok);
    QCOMPARE(romanize->result, QJsonObject());
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/script")),
             QJsonObject({{"romanize", true}}));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), true);

    const auto card = http.call("styles_set_persona_card", {{"slug", "work"}, {"card", "casual"}});
    QVERIFY(answered(card));
    QVERIFY(card->ok);
    QCOMPARE(bodyOf(lastExact(http.rig, "PATCH", "/v2/persona-styles/personas/work")),
             QJsonObject({{"active_card", "standard"}}));
    bool workCard = false;
    for (const QJsonValue &persona : stylesOf(http.rig).value(QStringLiteral("personas")).toArray())
        if (persona.toObject().value(QStringLiteral("slug")).toString() == QLatin1String("work"))
            workCard = persona.toObject().value(QStringLiteral("active_card")).toString() == QLatin1String("standard");
    QVERIFY(workCard);

    const auto encoded = http.call("styles_set_persona_card", {{"slug", "Work Style"}, {"card", "formal"}});
    QVERIFY(answered(encoded));
    QVERIFY(encoded->ok);
    QCOMPARE(countExact(http.rig, "PATCH", "/v2/persona-styles/personas/Work%20Style"), 1);

    const auto assign = http.call("styles_assign_app", {{"bundleId", "firefox"},
                                                        {"personaSlug", "work"},
                                                        {"expectedPersonaSlug", "global"}});
    QVERIFY(answered(assign));
    QVERIFY(assign->ok);
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/apps/assignment")),
             QJsonObject({{"app_bundle_id", "firefox"},
                          {"expected_persona_slug", "global"},
                          {"target_persona_slug", "work"}}));

    const auto tone = http.call("styles_set_app_tone",
                                {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "verbatim"}});
    QVERIFY(answered(tone));
    QVERIFY(tone->ok);
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/app")),
             QJsonObject({{"active_card", "standard"}, {"bundle_id", "slack"}, {"persona_slug", "work"}}));

    const auto reset = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(reset));
    QVERIFY(reset->ok);
    QCOMPARE(reset->result.value(QStringLiteral("undo_available")).toBool(), true);
    QCOMPARE(countExact(http.rig, "DELETE", "/v2/persona-styles/app?app_bundle_id=firefox"), 1);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetAvailable")).toBool(), true);

    const auto undo = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(undo));
    QVERIFY(undo->ok);
    QCOMPARE(bodyOf(lastExact(http.rig, "POST", "/v2/persona-styles/app/undo-reset")),
             QJsonObject({{"bundle_id", "firefox"}}));
    QCOMPARE(undo->result.value(QStringLiteral("app")).toObject().value(QStringLiteral("persona_slug")).toString(),
             QString("global"));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString());
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetAvailable")).toBool(), false);
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), 1);

    const int gets = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto apply = http.call("styles_apply_app_to_style", {{"bundleId", "slack"}});
    QVERIFY(answered(apply));
    QVERIFY(apply->ok);
    QCOMPARE(apply->result, QJsonObject());
    QCOMPARE(bodyOf(lastExact(http.rig, "POST", "/v2/persona-styles/app/apply-to-style")),
             QJsonObject({{"app_bundle_id", "slack"}}));
    QVERIFY(settled(http.rig));
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), gets + 1);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), false);

    const auto everywhere = http.call(
        "styles_save_rules",
        {{"scope", "everywhere"},
         {"baseRevision", 2},
         {"rules", QJsonArray{QJsonObject{{"id", "e1"}, {"text", " Do not use emoji "}},
                              QJsonObject{{"text", "Short sentences"}, {"suggestionId", "g1"}},
                              QJsonObject{{"text", "  "}}}}});
    QVERIFY(answered(everywhere));
    QVERIFY(everywhere->ok);
    QCOMPARE(everywhere->result.value(QStringLiteral("saved")).toBool(), true);
    QCOMPARE(everywhere->result.value(QStringLiteral("rules_revision")).toInt(), 3);
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/rules")),
             QJsonObject({{"base_revision", 2},
                          {"scope", "everywhere"},
                          {"rules", QJsonArray{QJsonObject{{"id", "e1"}, {"text", "Do not use emoji"}},
                                               QJsonObject{{"suggestion_id", "g1"}, {"text", "Short sentences"}}}}}));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("everywhere")).toObject().value(QStringLiteral("rules_revision")).toInt(),
             3);

    const auto appRules = http.call(
        "styles_save_rules",
        {{"scope", "app"},
         {"scopeBundleId", "slack"},
         {"scopePersonaSlug", "work"},
         {"rules", QJsonArray{QJsonObject{{"text", "No greetings"}}}},
         {"excludedRuleIds", QJsonArray{"e1", " "}}});
    QVERIFY(answered(appRules));
    QVERIFY(appRules->ok);
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/rules")),
             QJsonObject({{"bundle_id", "slack"},
                          {"excluded_rule_ids", QJsonArray{"e1"}},
                          {"rules", QJsonArray{QJsonObject{{"text", "No greetings"}}}},
                          {"scope", "app"}}));

    const auto omittedRevision = http.call("styles_save_rules", {{"rules", QJsonArray{QJsonObject{{"text", "Keep"}}}}});
    QVERIFY(answered(omittedRevision));
    QVERIFY(!bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/rules")).contains(QStringLiteral("base_revision")));
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/rules")).value(QStringLiteral("scope")).toString(),
             QString("everywhere"));

    const auto fallbackSlug = http.call(
        "styles_save_rules",
        {{"scope", "persona"}, {"personaSlug", "default"}, {"rules", QJsonArray{QJsonObject{{"text", "Named"}}}}});
    QVERIFY(answered(fallbackSlug));
    QCOMPARE(bodyOf(lastExact(http.rig, "PUT", "/v2/persona-styles/rules")).value(QStringLiteral("persona_slug")).toString(),
             QString("global"));
}

void AccountStylesTests::aServerRefusalIsTheServerTextAndDoesNotReload() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const QJsonObject before = stylesOf(http.rig);
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return jsonReply(403, {{"error", "script refused"}});
        if (request.method == "PATCH")
            return jsonReply(500, {{"message", "style refused"}});
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return std::nullopt;
        if (request.method == "PUT" && request.path == "/v2/persona-styles/apps/assignment")
            return jsonReply(409, {{"error", "not a styles conflict"}});
        return std::nullopt;
    };

    const auto romanize = http.call("styles_set_romanize", {{"enabled", false}});
    QVERIFY(answered(romanize));
    QVERIFY(!romanize->ok);
    QCOMPARE(romanize->count, 1);
    QCOMPARE(romanize->error.english(), QString("script refused"));
    QCOMPARE(stylesOf(http.rig), before);
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), 1);

    const auto card = http.call("styles_set_persona_card", {{"slug", "work"}, {"card", "formal"}});
    QVERIFY(answered(card));
    QVERIFY(!card->ok);
    QCOMPARE(card->error.english(), QString("style refused"));
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), 1);

    // A 409 on romanize is a plain refusal. Only the app and rules commands refresh.
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return jsonReply(409, {});
        return std::nullopt;
    };
    const auto conflictedScript = http.call("styles_set_romanize", {{"enabled", true}});
    QVERIFY(answered(conflictedScript));
    QVERIFY(!conflictedScript->ok);
    QCOMPARE(conflictedScript->error.english(), QString("Request failed (HTTP 409)."));
    QVERIFY(settled(http.rig));
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), 1);
    QCOMPARE(stylesOf(http.rig), before);
}

void AccountStylesTests::aFailedReadKeepsStylesUnloaded() {
    StylesHttp http;
    QVERIFY(http.open());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(500, {{"detail", "styles down"}});
        return std::nullopt;
    };
    const auto read = http.call("styles_get");
    QVERIFY(answered(read));
    QVERIFY(!read->ok);
    QCOMPARE(read->error.english(), QString("styles down"));
    QVERIFY(!http.rig.topic("styles").value(QStringLiteral("loaded")).toBool());
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("error")).toString(), QString("styles down"));

    const auto again = http.call("styles_set_romanize", {{"enabled", true}});
    QCOMPARE(again->count, 1);
    QCOMPARE(again->error.english(), QString(kLoading));
}

void AccountStylesTests::assignmentChangedRefreshesWithoutApplying() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const QJsonObject original = stylesOf(http.rig);
    const QJsonObject refreshed{{"romanize", false},
                                {"apps", QJsonArray{QJsonObject{{"bundle_id", "firefox"},
                                                                {"persona_slug", "other-device"}}}}};
    bool refresh = false;
    http.override = [&](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "GET" && request.path == "/v2/persona-styles" && refresh)
            return jsonReply(200, refreshed, true);
        if (request.method == "PUT" && request.path == "/v2/persona-styles/apps/assignment")
            return jsonReply(409, {{"error", "app_assignment_changed"}});
        if (request.method == "PUT" && request.path == "/v2/persona-styles/app")
            return jsonReply(422, {{"message", "rules_changed while saving the tone"}});
        if (request.method == "DELETE")
            return jsonReply(409, {{"detail", "try later"}});
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/apply-to-style")
            return jsonReply(409, {{"error", "app_assignment_changed"}});
        return std::nullopt;
    };

    refresh = true;
    const int gets = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto assign = http.call("styles_assign_app",
                                  {{"bundleId", "firefox"}, {"personaSlug", "work"}, {"expectedPersonaSlug", "global"}});
    QVERIFY(answered(assign));
    QVERIFY(!assign->ok);
    QCOMPARE(assign->count, 1);
    QCOMPARE(assign->error.english(), QString(kMoved));
    QCOMPARE(stylesOf(http.rig), original);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("error")).toString(), QString(kMoved));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("loading")).toBool(), true);
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "GET", "/v2/persona-styles") == gets + 1; }, 5000));

    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig), refreshed);

    const auto tone = http.call("styles_set_app_tone",
                                {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "formal"}});
    QVERIFY(answered(tone));
    QVERIFY(!tone->ok);
    QCOMPARE(tone->error.english(), QString(kMoved));
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));

    const auto reset = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(reset));
    QVERIFY(!reset->ok);
    QCOMPARE(reset->error.english(), QString(kMoved));
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));

    const auto apply = http.call("styles_apply_app_to_style", {{"bundleId", "slack"}});
    QVERIFY(answered(apply));
    QVERIFY(!apply->ok);
    QCOMPARE(apply->error.english(), QString(kMoved));
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("apps")).toArray().at(0).toObject().value(QStringLiteral("persona_slug")).toString(),
             QString("other-device"));
}

void AccountStylesTests::rulesChangedAdoptsTheServerCopyOrRefreshes() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const QJsonObject original = stylesOf(http.rig);
    const QJsonArray serverRules{QJsonObject{{"id", "e9"}, {"text", "From the other device"}}};
    bool holdRefresh = true;
    http.override = [&](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method != "PUT" || request.path != "/v2/persona-styles/rules")
            if (!(request.method == "GET" && request.path == "/v2/persona-styles"))
                return std::nullopt;
        if (request.method == "GET")
            return jsonReply(200, {{"romanize", true}, {"marker", "refreshed"}}, holdRefresh);
        const QJsonObject sent = bodyOf(request);
        if (sent.value(QStringLiteral("rules")).toArray().isEmpty())
            return jsonReply(409, {{"error", "rules_changed"}});
        if (sent.value(QStringLiteral("scope")).toString() == QLatin1String("app"))
            return jsonReply(409, {{"error", "app_assignment_changed"},
                                   {"rules", serverRules},
                                   {"rules_revision", 8}});
        return jsonReply(409, {{"error", "rules_changed and app_assignment_changed"},
                               {"rules", serverRules},
                               {"rules_revision", 4}});
    };

    const int gets = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto bare = http.call("styles_save_rules", {{"scope", "everywhere"}, {"rules", QJsonArray{}}});
    QVERIFY(answered(bare));
    QVERIFY(!bare->ok);
    QCOMPARE(bare->error.english(), QString(kRulesMoved));
    QCOMPARE(stylesOf(http.rig), original);
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "GET", "/v2/persona-styles") == gets + 1; }, 5000));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("refreshed"));

    holdRefresh = false;
    const auto adopted = http.call(
        "styles_save_rules",
        {{"scope", "everywhere"}, {"baseRevision", 2}, {"rules", QJsonArray{QJsonObject{{"text", "Mine"}}}}});
    QVERIFY(answered(adopted));
    QVERIFY(!adopted->ok);
    QCOMPARE(adopted->error.english(), QString(kRulesMoved));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("everywhere")).toObject().value(QStringLiteral("rules_revision")).toInt(),
             4);
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), gets + 1);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("error")).toString(), QString(kRulesMoved));

    const auto assignment = http.call(
        "styles_save_rules",
        {{"scope", "app"}, {"bundleId", "slack"}, {"rules", QJsonArray{QJsonObject{{"text", "App rule"}}}}});
    QVERIFY(answered(assignment));
    QVERIFY(!assignment->ok);
    QCOMPARE(assignment->error.english(), QString(kMoved));
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), gets + 1);

    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/rules")
            return jsonReply(200, {{"saved", false}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "after-rules"}}, true);
        return std::nullopt;
    };
    const int getsBefore = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto unsaved = http.call("styles_save_rules", {{"rules", QJsonArray{QJsonObject{{"text", "Keep"}}}}});
    QVERIFY(answered(unsaved));
    QVERIFY(!unsaved->ok);
    QCOMPARE(unsaved->error.english(), QString(kRulesFailed));
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "GET", "/v2/persona-styles") == getsBefore + 1; }, 5000));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("after-rules"));
}

void AccountStylesTests::toneRefusalAndANullPage() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const auto reset = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(reset));
    QVERIFY(reset->ok);

    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/app")
            return jsonReply(200, {{"saved", false}, {"page", QJsonValue::Null}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "tone-refresh"}}, true);
        return std::nullopt;
    };
    const auto unsaved = http.call("styles_set_app_tone",
                                  {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "formal"}});
    QVERIFY(answered(unsaved));
    QVERIFY(!unsaved->ok);
    QCOMPARE(unsaved->error.english(), QString(kToneFailed));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString());

    http.override = [](const FakeSarvam::Request &) -> std::optional<FakeSarvam::Response> { return std::nullopt; };
    QVERIFY(http.load());
    const auto resetAgain = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(resetAgain));

    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/app")
            return jsonReply(200, {{"saved", true}, {"page", QJsonValue::Null}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", true}}, true);
        return std::nullopt;
    };
    const auto blank = http.call("styles_set_app_tone",
                                {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "formal"}});
    QVERIFY(answered(blank));
    QVERIFY(blank->ok);
    QCOMPARE(blank->result.value(QStringLiteral("page")).isNull(), true);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), true);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString());
}

void AccountStylesTests::undoExpiryAndAnIncompleteReply() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const auto reset = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(reset));

    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/undo-reset")
            return jsonReply(410, {{"error", "gone"}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "after-expiry"}}, true);
        return std::nullopt;
    };
    const auto expired = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(expired));
    QVERIFY(!expired->ok);
    QCOMPARE(expired->error.english(), QString(kUndoExpired));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetAvailable")).toBool(), false);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString());
    QVERIFY(refreshHeld(http.rig));
    http.rig.sarvam.release();
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("after-expiry"));

    http.override = [](const FakeSarvam::Request &) -> std::optional<FakeSarvam::Response> { return std::nullopt; };
    QVERIFY(http.load());
    const auto resetAgain = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(resetAgain));
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/undo-reset")
            return jsonReply(400, {{"error", "undo_expired"}});
        return std::nullopt;
    };
    const int gets = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto named = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(named));
    QVERIFY(!named->ok);
    QCOMPARE(named->error.english(), QString(kUndoExpired));
    QVERIFY(settled(http.rig));
    QVERIFY(countExact(http.rig, "GET", "/v2/persona-styles") > gets);

    http.override = [](const FakeSarvam::Request &) -> std::optional<FakeSarvam::Response> { return std::nullopt; };
    QVERIFY(http.load());
    const auto resetThird = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(resetThird));
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/undo-reset")
            return jsonReply(400, {{"error", "still there"}});
        return std::nullopt;
    };
    const int getsBeforePlain = countExact(http.rig, "GET", "/v2/persona-styles");
    const auto plain = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(plain));
    QVERIFY(!plain->ok);
    QCOMPARE(plain->error.english(), QString("still there"));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));
    QCOMPARE(countExact(http.rig, "GET", "/v2/persona-styles"), getsBeforePlain);

    http.override = [](const FakeSarvam::Request &) -> std::optional<FakeSarvam::Response> { return std::nullopt; };
    QVERIFY(http.load());
    const auto resetFourth = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(resetFourth));
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/undo-reset")
            return jsonReply(200, {{"ok", true}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "undo-reread"}});
        return std::nullopt;
    };
    const auto incomplete = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(incomplete));
    QVERIFY(incomplete->ok);
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("undo-reread"));

    http.override = [](const FakeSarvam::Request &) -> std::optional<FakeSarvam::Response> { return std::nullopt; };
    QVERIFY(http.load());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "POST" && request.path == "/v2/persona-styles/app/undo-reset")
            return jsonReply(200, {{"page", QJsonValue::Null},
                                   {"app", QJsonObject{{"bundle_id", "firefox"}, {"persona_slug", "work"}}}});
        if (request.method == "GET")
            return jsonReply(200, {{"marker", "page-null-undo"}});
        return std::nullopt;
    };
    const auto pageNull = http.call("styles_undo_app_reset", {{"bundleId", "firefox"}});
    QVERIFY(answered(pageNull));
    QVERIFY(pageNull->ok);
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("page-null-undo"));
}

void AccountStylesTests::undoOfTheSameAppIsForgotten() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    const auto reset = http.call("styles_reset_app", {{"bundleId", "firefox"}});
    QVERIFY(answered(reset));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));

    const auto other = http.call("styles_assign_app", {{"bundleId", "slack"}, {"personaSlug", "work"}});
    QVERIFY(answered(other));
    QVERIFY(other->ok);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString("firefox"));

    const auto same = http.call("styles_assign_app", {{"bundleId", "Firefox"}, {"personaSlug", "global"}});
    QVERIFY(answered(same));
    QVERIFY(same->ok);
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetBundleId")).toString(), QString());
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("undoResetAvailable")).toBool(), false);
}

void AccountStylesTests::twoSavesAreEachAnsweredOnce() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return jsonReply(200, {{"romanize", bodyOf(request).value(QStringLiteral("romanize")).toBool()}}, true);
        return std::nullopt;
    };

    const auto first = http.call("styles_set_romanize", {{"enabled", true}});
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "PUT", "/v2/persona-styles/script") == 1; }, 5000));
    const auto second = http.call("styles_set_romanize", {{"enabled", false}});
    QTest::qWait(50);
    QCOMPARE(second->count, 0);
    QCOMPARE(countExact(http.rig, "PUT", "/v2/persona-styles/script"), 1);

    http.rig.sarvam.release();
    QVERIFY(answered(first));
    QCOMPARE(first->count, 1);
    QVERIFY(first->ok);
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "PUT", "/v2/persona-styles/script") == 2; }, 5000));
    QCOMPARE(second->count, 0);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), true);

    http.rig.sarvam.release();
    QVERIFY(answered(second));
    QCOMPARE(second->count, 1);
    QVERIFY(second->ok);
    QCOMPARE(first->count, 1);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), false);
}

void AccountStylesTests::aSlowReadNeverUndoesALaterSave() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "stale"}}, true);
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return jsonReply(200, {{"romanize", true}}, true);
        return std::nullopt;
    };

    const auto read = http.call("styles_get");
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "GET", "/v2/persona-styles") == 2; }, 5000));
    const auto save = http.call("styles_set_romanize", {{"enabled", true}});
    QTest::qWait(50);
    QCOMPARE(save->count, 0);
    QCOMPARE(countExact(http.rig, "PUT", "/v2/persona-styles/script"), 0);

    http.rig.sarvam.release();
    QVERIFY(answered(read));
    QCOMPARE(read->count, 1);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("stale"));
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "PUT", "/v2/persona-styles/script") == 1; }, 5000));
    QCOMPARE(save->count, 0);

    http.rig.sarvam.release();
    QVERIFY(answered(save));
    QCOMPARE(save->count, 1);
    QVERIFY(save->ok);
    QCOMPARE(read->count, 1);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("romanize")).toBool(), true);
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("stale"));
}

void AccountStylesTests::signOutAnswersASaveThatIsStillWaiting() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/script")
            return jsonReply(200, {{"romanize", true}}, true);
        return std::nullopt;
    };
    const auto save = http.call("styles_set_romanize", {{"enabled", true}});
    QVERIFY(QTest::qWaitFor([&] { return countExact(http.rig, "PUT", "/v2/persona-styles/script") == 1; }, 5000));
    const auto out = http.call("sign_out");
    QCOMPARE(out->count, 1);
    QVERIFY(answered(save));
    QCOMPARE(save->count, 1);
    QVERIFY(!save->ok);
    QCOMPARE(save->error.english(), QString("Your account changed before Kivi finished this."));
}

void AccountStylesTests::aSuccessfulRefreshClearsTheConflictError() {
    StylesHttp http;
    QVERIFY(http.open());
    QVERIFY(http.load());
    http.override = [](const FakeSarvam::Request &request) -> std::optional<FakeSarvam::Response> {
        if (request.method == "PUT" && request.path == "/v2/persona-styles/apps/assignment")
            return jsonReply(409, {{"error", "app_assignment_changed"}});
        if (request.method == "GET" && request.path == "/v2/persona-styles")
            return jsonReply(200, {{"romanize", false}, {"marker", "fresh"}});
        return std::nullopt;
    };
    const auto assign = http.call("styles_assign_app", {{"bundleId", "firefox"}, {"personaSlug", "work"}});
    QVERIFY(answered(assign));
    QVERIFY(!assign->ok);
    QCOMPARE(assign->error.english(), QString(kMoved));
    QVERIFY(settled(http.rig));
    QCOMPARE(stylesOf(http.rig).value(QStringLiteral("marker")).toString(), QString("fresh"));
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("error")).toString(), QString());
    QCOMPARE(http.rig.topic("styles").value(QStringLiteral("loading")).toBool(), false);
}

QTEST_GUILESS_MAIN(AccountStylesTests)
#include "account_styles_tests.moc"
