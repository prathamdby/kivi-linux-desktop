#pragma once

#include "fake_servers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

namespace support {

inline QJsonObject parseObject(const char *text) {
    return QJsonDocument::fromJson(text).object();
}

// Made-up answers for the account and settings requests of the service. Install
// it with `sarvam.respond = fakeKivi`.
inline FakeSarvam::Response fakeKivi(const FakeSarvam::Request &request) {
    const QByteArray path = request.path.left(request.path.indexOf('?') < 0 ? request.path.size()
                                                                          : request.path.indexOf('?'));
    const QJsonObject body = QJsonDocument::fromJson(request.body).object();
    const auto ok = [](const QJsonObject &json, int delayMs = 0) {
        return FakeSarvam::Response{200, compactJson(json), delayMs};
    };
    const auto refuse = [](int status, const char *json) { return FakeSarvam::Response{status, json}; };

    if (path == "/identity/self-service/login/api")
        return ok(parseObject(R"({"id":"flow-1","session_token_exchange_code":"exchange",
            "issued_at":"2020-03-01T10:00:00Z",
            "ui":{"action":"https://login.sarvam.ai/identity/self-service/login?flow=flow-1"}})"));
    if (path == "/identity/self-service/login") {
        const QString method = body.value("method").toString();
        if (method == "oidc")
            return refuse(422, R"({"redirect_browser_to":"https://accounts.example/o/authorize?state=1"})");
        if (method == "code" && !body.contains("code"))
            return ok(parseObject(R"({"id":"flow-2","ui":{"action":"https://login.sarvam.ai/identity/self-service/login?flow=flow-2"}})"));
        if (body.value("password").toString() == "wrong" || body.value("code").toString() == "000000")
            return refuse(400, R"({"ui":{"messages":[{"text":"The provided credentials are invalid."}]}})");
        return ok({{"session_token", "session-token"}});
    }
    if (path == "/identity/sessions/token-exchange")
        return ok(parseObject(R"({"session_token":"session-token",
            "session":{"authenticated_at":"2020-03-01T10:00:05Z"}})"));
    if (path == "/identity/sessions/whoami")
        return ok(parseObject(R"({"identity":{"id":"user-1",
            "traits":{"email":"demo@example.com","name":"Demo User"}}})"));
    if (path == "/identity/self-service/logout/api")
        return FakeSarvam::Response{204, ""};
    if (path == "/auth/done/windows")
        return FakeSarvam::Response{200, "<a href=\"http://127.0.0.1:51234/callback\">done</a>"};
    if (path == "/api/v2/auth/jwt")
        return ok({{"token", fakeOrgJwt({{"org_id", "org-1"}, {"workspace_id", "workspace-1"}})},
                   {"expires_at", "2100-01-01T00:00:00Z"}});
    if (path == "/api/v2/me/orgs-with-workspaces")
        return ok(parseObject(R"({"orgs":[{"org_id":"org-1","name":"Demo Team","role":"owner","is_default":true}]})"));
    if (path == "/v1/usage")
        return ok(parseObject(R"({"allowed":true,"plan":"pro","period_end":"2020-07-01",
            "weekly_word_limit":5000,"weekly_billable_word_count":1234,"weekly_words_remaining":3766})"));
    if (path == "/v1/billing/entitlement")
        return ok(parseObject(R"({"plan":"pro","plan_expires_at":"2100-01-01T00:00:00Z"})"), 60);
    if (path == "/v1/privacy-settings")
        return ok({{"privacy_mode", false},
                   {"data_retention_enabled", body.value("data_retention_enabled").toBool(true)},
                   {"enforced_by_org", false},
                   {"zdr_active", false},
                   {"org_policy", QJsonObject{{"org_id", "org-1"}, {"enforce_zdr", false},
                                              {"privacy_mode", false}}}},
                  30);
    if (path == "/v1/privacy-settings/deletion-request")
        return ok({{"id", "del-1"}, {"user_id", "user-1"},
                   {"status", request.method == "POST" ? "pending" : "cancelled"},
                   {"requested_at", "2020-06-15T10:00:00Z"}, {"purge_at", "2100-06-22T10:00:00Z"}});
    if (path == "/v1/org/privacy-policy") {
        QJsonObject policy{{"org_id", "org-1"}, {"enforce_zdr", false}, {"privacy_mode", false}};
        for (auto it = body.begin(); it != body.end(); ++it)
            policy.insert(it.key(), it.value());
        return ok(policy);
    }
    if (path == "/v1/edit")
        return ok({{"text", "edited words"}});
    if (path.startsWith("/v1/spoken-shortcuts"))
        return ok(parseObject(R"({"shortcuts":[
            {"id":"s1","trigger":"my address","replacement":"12 Demo Street","description":"Home","is_active":true},
            {"id":"s2","trigger":"sign off","replacement":"Thanks","description":"","is_active":false}],
            "active_count":1,"active_limit":20})"));
    if (path.startsWith("/v1/memory-forest"))
        return ok(parseObject(R"({"scope_catalog":[{"id":"scope-all","scope_type":"everywhere","ancestor_scope_node_ids":[]}],
            "trees":[{"node":{"id":"m1","canonical_words":"Kivi","description":"The app","state":"active",
              "kind":"term","origin":"manual","learning_enabled":true,"created_at":"2020-05-01T09:00:00Z",
              "scopes":[{"scope_node_id":"scope-all","display_name":"Everywhere"}]},
              "aliases":[{"id":"a1","heard_form":"keevee","state":"active"}],"children":[]}],
            "dictionary_metadata":{"terms":[{"object_id":"m1","categories":["technical_terms"],"usage_count":3}]},
            "tombstones":[{"id":"t1","canonical_words":"Old Name","description":"Forgotten","reason":"user_forgot",
              "learning_enabled":true,"scopes":[],"created_at":"2020-04-01T09:00:00Z"}]})"));
    if (path == "/v2/persona-styles")
        return ok(parseObject(R"({"romanize":false,
            "everywhere":{"rules_revision":2,"rules":[{"id":"e1","text":"Do not use emoji","applied":true}]},
            "personas":[
              {"slug":"global","display_name":"Other Apps","is_global":true,"sort_index":0,"active_card":"standard","rules_revision":1,"rules":[]},
              {"slug":"work","display_name":"Work","is_global":false,"sort_index":1,"active_card":"formal","rules_revision":1,"rules":[]}],
            "apps":[{"bundle_id":"firefox","name":"Firefox","persona_slug":"global","use_count":3,"placement":"assigned"},
              {"bundle_id":"slack","name":"Slack","persona_slug":"work","use_count":2,"placement":"assigned"}]})"));
    if (path == "/v2/persona-styles/rules")
        return ok({{"saved", true}, {"rules_revision", body.value("base_revision").toInt() + 1},
                   {"rules", body.value("rules").toArray()}});
    if (path == "/v2/persona-styles/app" && request.method == "DELETE")
        return ok({{"undo_available", true}});
    if (path == "/v2/persona-styles/app/undo-reset")
        return ok({{"app", QJsonObject{{"bundle_id", "firefox"}, {"persona_slug", "global"}}}});
    if (path.startsWith("/v2/persona-styles"))
        return ok({});
    return refuse(404, R"({"error":"not faked"})");
}

} // namespace support
