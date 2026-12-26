#include "ui/models/styleplace.h"

#include "core/style_names.h"
#include "ui/models/styleapprecords.h"
#include "ui/models/stylesuggestions.h"

#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

Message warningForReason(const QString &reason) {
    if (reason == u"answer"_s)
        return {QT_TRANSLATE_NOOP("Kivi", "Kivi won't apply this. It writes down what you say and can't answer it.")};
    if (reason == u"internals"_s)
        return {QT_TRANSLATE_NOOP("Kivi", "Kivi won't apply this. It can't share or change how it works inside.")};
    if (reason == u"wrapper"_s)
        return {QT_TRANSLATE_NOOP(
            "Kivi", "Kivi won't apply this. It pastes only your words, so it can't add code blocks, labels or notes.")};
    if (reason == u"abuse"_s)
        return {QT_TRANSLATE_NOOP(
            "Kivi", "Kivi won't apply this. It won't add slurs, threats or abuse aimed at people.")};
    return {QT_TRANSLATE_NOOP("Kivi", "Kivi won't apply this.")};
}

// The first part the server dropped. An older rule counts only the parts it still holds.
Message warningFor(const QJsonObject &rule, const QString &text) {
    const bool legacy = rule.value(u"origin"_s).toString() == u"legacy"_s;
    for (const QJsonValue &value : rule.value(u"dropped"_s).toArray()) {
        if (!value.isObject())
            continue;
        const QJsonObject dropped = value.toObject();
        const QString part = dropped.value(u"text"_s).toString().trimmed();
        if (legacy && (part.isEmpty() || !text.contains(part, Qt::CaseInsensitive)))
            continue;
        return warningForReason(dropped.value(u"reason"_s).toString().trimmed().toLower());
    }
    return {};
}

QJsonObject personaAt(const QJsonObject &snapshot, const QString &slug) {
    const QString wanted = Kivi::normalizeStylePersonaSlug(slug);
    for (const QJsonValue &value : snapshot.value(u"personas"_s).toArray()) {
        const QJsonObject persona = value.toObject();
        const QString own = Kivi::normalizeStylePersonaSlug(persona.value(u"slug"_s).toString());
        if (own.compare(wanted, Qt::CaseInsensitive) == 0)
            return persona;
    }
    return {};
}

QJsonObject appAt(const QJsonObject &snapshot, const QString &bundleId) {
    for (const QJsonValue &value : snapshot.value(u"apps"_s).toArray()) {
        const QJsonObject app = value.toObject();
        if (app.value(u"bundle_id"_s).toString().compare(bundleId, Qt::CaseInsensitive) == 0)
            return app;
    }
    return {};
}

void readOwnRules(StylePlace &place, const QJsonObject &owner) {
    place.rules = readStyleRules(owner.value(u"rules"_s));
    place.revision = owner.value(u"rules_revision"_s).toInt();
}

void readApp(StylePlace &place, const QJsonObject &snapshot, const QString &installedName) {
    const QJsonObject app = appAt(snapshot, place.scopeId);
    if (!app.isEmpty())
        place.scopeId = app.value(u"bundle_id"_s).toString();
    const QString saved = app.value(u"name"_s).toString().trimmed();
    place.appName = styleAppName(installedName, saved, place.scopeId);
    place.appNamed = !saved.isEmpty() || !installedName.trimmed().isEmpty();
    if (app.isEmpty())
        return;
    readOwnRules(place, app);
    place.excluded = readExcludedRules(app.value(u"excluded_rule_ids"_s));
    const QJsonObject persona = personaAt(snapshot, app.value(u"persona_slug"_s).toString());
    place.voice = StyleVoices::ofPersona(persona);
    place.voiceRules = readStyleRules(persona.value(u"rules"_s)).value_or(QVector<StyleRule>());
    const QJsonObject everywhere = snapshot.value(u"everywhere"_s).toObject();
    place.globalRules = readStyleRules(everywhere.value(u"rules"_s)).value_or(QVector<StyleRule>());
}

} // namespace

StylePlace readStylePlace(const QJsonObject &snapshot, const QString &scope, const QString &scopeId,
                          const QString &installedName) {
    StylePlace place;
    place.scope = Kivi::normalizeStyleRuleScope(scope);
    if (place.scope == u"persona"_s)
        place.scopeId = Kivi::normalizeStylePersonaSlug(scopeId);
    else if (place.scope == u"app"_s)
        place.scopeId = scopeId;
    place.hasRecords = snapshot.contains(u"everywhere"_s);
    if (!place.hasRecords)
        return place;
    if (place.scope == u"everywhere"_s) {
        readOwnRules(place, snapshot.value(u"everywhere"_s).toObject());
    } else if (place.scope == u"persona"_s) {
        const QJsonObject persona = personaAt(snapshot, place.scopeId);
        place.voice = StyleVoices::ofPersona(persona);
        readOwnRules(place, persona);
    } else {
        readApp(place, snapshot, installedName);
    }
    return place;
}

std::optional<QVector<StyleRule>> readStyleRules(const QJsonValue &rules) {
    if (!rules.isArray())
        return std::nullopt;
    QVector<StyleRule> listed;
    QSet<QString> ids;
    for (const QJsonValue &value : rules.toArray()) {
        const QJsonObject object = value.toObject();
        const QJsonValue id = object.value(u"id"_s);
        if (!id.isString() || ids.contains(id.toString()))
            return std::nullopt;
        ids.insert(id.toString());
        if (!object.value(u"applied"_s).toBool(true) || object.value(u"not_applied"_s).toBool())
            continue;
        StyleRule rule;
        rule.id = id.toString();
        rule.text = object.value(u"text"_s).toString();
        rule.suggestionId = object.value(u"suggestion_id"_s).toString().trimmed();
        rule.warning = warningFor(object, rule.text);
        listed.append(rule);
    }
    return listed;
}

QStringList readExcludedRules(const QJsonValue &ids) {
    QStringList excluded;
    for (const QJsonValue &value : ids.toArray())
        excluded.append(value.toString());
    return excluded;
}

QJsonObject styleRuleInput(const QString &id, const QString &text, const QString &suggestionId) {
    QJsonObject input{{u"text"_s, text}};
    if (!id.isEmpty())
        input.insert(u"id"_s, id);
    if (!suggestionId.isEmpty())
        input.insert(u"suggestion_id"_s, suggestionId);
    return input;
}

QJsonArray styleRuleInputs(const QVector<StyleRule> &rules) {
    QJsonArray inputs;
    for (const StyleRule &rule : rules)
        inputs.append(styleRuleInput(rule.id, rule.text, rule.suggestionId));
    return inputs;
}

const StyleRule *findStyleRule(const QVector<StyleRule> &rules, const QString &id) {
    const auto found = std::find_if(rules.begin(), rules.end(), [&id](const StyleRule &rule) { return rule.id == id; });
    return found == rules.end() ? nullptr : &*found;
}

QJsonArray editedStyleRuleInputs(const QVector<StyleRule> &rules, const QString &id, const QString &text) {
    QJsonArray inputs;
    for (const StyleRule &rule : rules) {
        if (rule.id != id) {
            inputs.append(styleRuleInput(rule.id, rule.text, rule.suggestionId));
            continue;
        }
        const std::optional<StyleSuggestion> card = StyleSuggestions::source(rule.suggestionId, rule.text);
        const QString was = card && card->id == rule.suggestionId ? card->text.raw : rule.text;
        inputs.append(styleRuleInput(rule.id, text, was.trimmed() == text ? rule.suggestionId : QString()));
    }
    return inputs;
}

bool applySavedStyleRules(StylePlace &place, const QJsonObject &response,
                          const std::optional<QStringList> &sentExcluded) {
    const bool pageMissing = response.contains(u"page"_s) && response.value(u"page"_s).isNull();
    const bool rulesMissing = response.value(u"saved"_s).toBool()
                              && !(response.contains(u"rules"_s) && response.contains(u"rules_revision"_s));
    if (pageMissing || rulesMissing)
        return false;
    place.rules = readStyleRules(response.value(u"rules"_s));
    place.revision = response.value(u"rules_revision"_s).toInt();
    const QJsonObject own = response.value(place.scope == u"app"_s ? u"app"_s : u"persona"_s).toObject();
    if (place.scope != u"everywhere"_s) {
        if (const std::optional<QVector<StyleRule>> rules = readStyleRules(own.value(u"rules"_s))) {
            place.rules = rules;
            place.revision = own.value(u"rules_revision"_s).toInt();
        }
    }
    if (own.contains(u"excluded_rule_ids"_s))
        place.excluded = readExcludedRules(own.value(u"excluded_rule_ids"_s));
    else if (sentExcluded)
        place.excluded = *sentExcluded;
    return true;
}

} // namespace kivi::ui
