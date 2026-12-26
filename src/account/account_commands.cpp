#include "account/account.h"

#include <QHash>
#include <QJsonArray>

namespace kivi::account {

namespace {

using Handler = void (*)(Data &data, const QJsonObject &params, Reply reply);

struct Command {
    // What a signed-out person is told.
    const char *signedOut;
    Handler run;
};

const char *const kShortcuts = QT_TRANSLATE_NOOP("Kivi", "Sign in to manage spoken shortcuts.");
const char *const kMemory = QT_TRANSLATE_NOOP("Kivi", "Sign in to manage memory.");
const char *const kPrivacy = QT_TRANSLATE_NOOP("Kivi", "Sign in to manage privacy and data.");
const char *const kStyles = QT_TRANSLATE_NOOP("Kivi", "Sign in to manage styles.");
const char *const kUsage = QT_TRANSLATE_NOOP("Kivi", "Sign in to view your plan and usage.");

QString text(const QJsonObject &params, const char *key) {
    return params.value(QLatin1String(key)).toString();
}

std::optional<bool> flag(const QJsonObject &params, const char *key) {
    if (!params.contains(QLatin1String(key)))
        return std::nullopt;
    return params.value(QLatin1String(key)).toBool();
}

// Blank rules and exclusions are dropped before anything is sent.
StylesResource::Rules rulesFrom(const QJsonObject &params) {
    StylesResource::Rules change;
    change.scope = params.value(QStringLiteral("scope")).toString(QStringLiteral("everywhere"));
    change.personaSlug = params.value(QStringLiteral("scopePersonaSlug")).toString(text(params, "personaSlug"));
    change.bundleId = params.value(QStringLiteral("scopeBundleId")).toString(text(params, "bundleId"));
    if (params.contains(QStringLiteral("baseRevision")))
        change.baseRevision = params.value(QStringLiteral("baseRevision")).toInt();
    for (const QJsonValue &value : params.value(QStringLiteral("rules")).toArray()) {
        const QJsonObject rule = value.toObject();
        const QString words = text(rule, "text").trimmed();
        if (words.isEmpty())
            continue;
        QJsonObject entry{{QStringLiteral("text"), words}};
        if (!text(rule, "id").isEmpty())
            entry.insert(QStringLiteral("id"), text(rule, "id"));
        if (!text(rule, "suggestionId").isEmpty())
            entry.insert(QStringLiteral("suggestion_id"), text(rule, "suggestionId"));
        change.rules.append(entry);
    }
    if (params.contains(QStringLiteral("excludedRuleIds"))) {
        QJsonArray excluded;
        for (const QJsonValue &value : params.value(QStringLiteral("excludedRuleIds")).toArray()) {
            const QString id = value.toString().trimmed();
            if (!id.isEmpty())
                excluded.append(id);
        }
        change.excludedRuleIds = excluded;
    }
    return change;
}

const QHash<QString, Command> &table() {
    static const QHash<QString, Command> commands{
        {"usage_get", {kUsage, [](Data &data, const QJsonObject &params, Reply reply) {
             data.usage().refresh(params.value(QLatin1String("retry")).toBool(), std::move(reply));
         }}},
        {"shortcuts_list", {kShortcuts, [](Data &data, const QJsonObject &, Reply reply) {
             data.shortcuts().load(std::move(reply));
         }}},
        {"shortcuts_create", {kShortcuts, [](Data &data, const QJsonObject &p, Reply reply) {
             data.shortcuts().create(text(p, "trigger"), text(p, "replacement"), text(p, "description"),
                                     std::move(reply));
         }}},
        {"shortcuts_update", {kShortcuts, [](Data &data, const QJsonObject &p, Reply reply) {
             data.shortcuts().update(text(p, "itemId"), text(p, "trigger"), text(p, "replacement"),
                                     text(p, "description"), std::move(reply));
         }}},
        {"shortcuts_delete", {kShortcuts, [](Data &data, const QJsonObject &p, Reply reply) {
             data.shortcuts().remove(text(p, "itemId"), std::move(reply));
         }}},
        {"memory_get", {kMemory, [](Data &data, const QJsonObject &, Reply reply) {
             data.memory().load(std::move(reply));
         }}},
        {"memory_create", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().create(text(p, "canonicalWords"), text(p, "description"), text(p, "category"),
                                  text(p, "heardForm"), std::move(reply));
         }}},
        {"memory_update", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().update(text(p, "itemId"), text(p, "canonicalWords"), text(p, "description"),
                                  text(p, "category"), std::move(reply));
         }}},
        {"memory_delete", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().remove(text(p, "itemId"), std::move(reply));
         }}},
        {"memory_add_alias", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().addAlias(text(p, "ownerId"), text(p, "heardForm"), std::move(reply));
         }}},
        {"memory_delete_alias", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().removeAlias(text(p, "itemId"), std::move(reply));
         }}},
        {"memory_set_learning", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().setLearning(text(p, "itemId"),
                                       p.value(QLatin1String("learningEnabled")).toBool(true), std::move(reply));
         }}},
        {"memory_restore", {kMemory, [](Data &data, const QJsonObject &p, Reply reply) {
             data.memory().restore(text(p, "itemId"), std::move(reply));
         }}},
        {"privacy_get", {kPrivacy, [](Data &data, const QJsonObject &, Reply reply) {
             data.privacy().load(std::move(reply));
         }}},
        {"privacy_set_retention", {kPrivacy, [](Data &data, const QJsonObject &p, Reply reply) {
             data.privacy().setRetention(p.value(QLatin1String("enabled")).toBool(true), std::move(reply));
         }}},
        {"privacy_schedule_deletion", {kPrivacy, [](Data &data, const QJsonObject &, Reply reply) {
             data.privacy().scheduleDeletion(std::move(reply));
         }}},
        {"privacy_cancel_deletion", {kPrivacy, [](Data &data, const QJsonObject &, Reply reply) {
             data.privacy().cancelDeletion(std::move(reply));
         }}},
        {"privacy_set_org_policy", {kPrivacy, [](Data &data, const QJsonObject &p, Reply reply) {
             data.privacy().setOrgPolicy(flag(p, "enforceZdr"), flag(p, "privacyMode"), std::move(reply));
         }}},
        {"styles_get", {kStyles, [](Data &data, const QJsonObject &, Reply reply) {
             data.styles().load(std::move(reply));
         }}},
        {"styles_set_romanize", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().setRomanize(p.value(QLatin1String("enabled")).toBool(true), std::move(reply));
         }}},
        {"styles_set_persona_card", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().setPersonaCard(text(p, "slug"), text(p, "card"), std::move(reply));
         }}},
        {"styles_assign_app", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().assignApp(text(p, "bundleId"), text(p, "personaSlug"), text(p, "expectedPersonaSlug"),
                                     std::move(reply));
         }}},
        {"styles_set_app_tone", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().setAppTone(text(p, "bundleId"), text(p, "personaSlug"), text(p, "card"), std::move(reply));
         }}},
        {"styles_reset_app", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().resetApp(text(p, "bundleId"), std::move(reply));
         }}},
        {"styles_undo_app_reset", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().undoAppReset(text(p, "bundleId"), std::move(reply));
         }}},
        {"styles_apply_app_to_style", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().applyAppToStyle(text(p, "bundleId"), std::move(reply));
         }}},
        {"styles_save_rules", {kStyles, [](Data &data, const QJsonObject &p, Reply reply) {
             data.styles().saveRules(rulesFrom(p), std::move(reply));
         }}},
    };
    return commands;
}

} // namespace

void Account::registerCommands(Commands &commands) {
    m_commands = &commands;
    registerSignIn(commands);
    for (auto it = table().constBegin(); it != table().constEnd(); ++it) {
        const Command command = it.value();
        commands.command(it.key(), [this, command](const QJsonObject &request, Reply reply) {
            if (m_scope)
                command.run(*m_data, request, std::move(reply));
            else
                reply(false, {}, {command.signedOut});
        });
    }
    for (const QString &topic : {QStringLiteral("privacy"), QStringLiteral("styles"), QStringLiteral("memory"),
                                 QStringLiteral("shortcuts"), QStringLiteral("usage")}) {
        commands.topic(topic, [this, topic] {
            const Resource *found = resource(topic);
            return found ? found->snapshot() : QJsonObject();
        });
    }
}

// A sign-in command answers with the status as soon as the attempt has begun;
// how it ends shows in the status and the shared notice.
void Account::registerSignIn(Commands &commands) {
    const auto on = [this, &commands](const char *name, std::function<void(const QJsonObject &)> act) {
        commands.command(QLatin1String(name), [this, act = std::move(act)](const QJsonObject &request, Reply reply) {
            m_notices.clearError();
            act(request);
            reply(true, m_commands->status(), {});
        });
    };
    on("otp_request", [this](const QJsonObject &request) {
        m_auth.requestEmailCode(text(request, "email"), signInEnded());
    });
    on("otp_verify", [this](const QJsonObject &request) {
        m_auth.submitEmailCode(text(request, "code"), signInEnded());
    });
    on("login_password", [this](const QJsonObject &request) {
        m_auth.signInWithPassword(text(request, "email"), text(request, "password"), signInEnded());
    });
    on("google_signin", [this](const QJsonObject &) { m_auth.signInWithGoogle(signInEnded()); });
    on("google_cancel", [this](const QJsonObject &) {
        if (m_auth.state().oauthPending)
            m_auth.cancelSignIn();
        else
            emit signInStateChanged();
    });
    // Answers last, so that whoever ends the service on the answer stays signed out.
    commands.command(QStringLiteral("sign_out"), [this](const QJsonObject &, Reply reply) {
        m_notices.clearError();
        signOut([this, reply = std::move(reply)] { reply(true, m_commands->status(), {}); });
    });
}

} // namespace kivi::account
