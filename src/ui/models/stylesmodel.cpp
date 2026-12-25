#include "ui/models/stylesmodel.h"

#include "core/style_names.h"
#include "ui/models/stylerows.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

StylesModel::StylesModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("styles"))
            applyEvent(unwrapEvent(payload));
    });
}

void StylesModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject snapshot = payload.value(QStringLiteral("snapshot")).toObject();
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
    m_error = errorText(payload);
    m_romanize = snapshot.value(QStringLiteral("romanize")).toBool(true);
    m_personas = personaRows(snapshot);
    m_apps = styledAppRows(snapshot);
    m_everywhereRules = everywhereRuleRows(snapshot);
    m_everywhereRulesRevision = snapshot.value(QStringLiteral("everywhere")).toObject()
                                    .value(QStringLiteral("rules_revision")).toInt();
    m_undoResetBundleId = payload.value(QStringLiteral("undoResetBundleId")).toString();
    m_undoResetAvailable = payload.value(QStringLiteral("undoResetAvailable")).toBool(false);
    emit changed();
}

void StylesModel::refresh() {
    m_error.clear();
    if (!client()->connected()) {
        m_loaded = false;
        m_loading = false;
        m_error = tr("Kivi is not running.");
        emit changed();
        return;
    }
    if (!signedIn()) {
        applyEvent(QJsonObject{{QStringLiteral("snapshot"), QJsonObject()},
                               {QStringLiteral("loaded"), false},
                               {QStringLiteral("loading"), false},
                               {QStringLiteral("error"), QString()}});
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("styles_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

bool StylesModel::prepareMutation() {
    m_error.clear();
    if (!client()->connected()) {
        m_error = tr("Kivi is not running.");
        emit changed();
        return false;
    }
    if (!signedIn()) {
        m_error = tr("Sign in to manage styles.");
        emit changed();
        return false;
    }
    m_loading = true;
    emit changed();
    return true;
}

void StylesModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

void StylesModel::setRomanize(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        prepareMutation();
        return;
    }
    m_romanize = enabled;
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("styles_set_romanize"), {{QStringLiteral("enabled"), enabled}});
}

void StylesModel::setPersonaCard(const QString &slug, const QString &card) {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("styles_set_persona_card"),
             {{QStringLiteral("slug"), slug}, {QStringLiteral("card"), card}});
}

void StylesModel::assignApp(const QString &bundleId, const QString &personaSlug,
                            const QString &expectedPersonaSlug) {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("styles_assign_app"),
             {{QStringLiteral("bundleId"), bundleId},
              {QStringLiteral("personaSlug"), personaSlug},
              {QStringLiteral("expectedPersonaSlug"), expectedPersonaSlug}});
}

void StylesModel::setAppTone(const QString &bundleId, const QString &personaSlug, const QString &card) {
    if (bundleId.trimmed().isEmpty() || personaSlug.trimmed().isEmpty())
        return;
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("styles_set_app_tone"),
             {{QStringLiteral("bundleId"), bundleId},
              {QStringLiteral("personaSlug"), Kivi::normalizeStylePersonaSlug(personaSlug)},
              {QStringLiteral("card"), Kivi::normalizeStyleCard(card)}});
}

void StylesModel::resetApp(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareMutation())
        return;
    mutation(QStringLiteral("styles_reset_app"), {{QStringLiteral("bundleId"), bundleId}});
}

void StylesModel::undoAppReset(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareMutation())
        return;
    mutation(QStringLiteral("styles_undo_app_reset"), {{QStringLiteral("bundleId"), bundleId}});
}

void StylesModel::applyAppToStyle(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !prepareMutation())
        return;
    mutation(QStringLiteral("styles_apply_app_to_style"), {{QStringLiteral("bundleId"), bundleId}});
}

void StylesModel::addRule(const QString &text) {
    addScopedRule(QStringLiteral("everywhere"), QString(), text);
}

void StylesModel::removeRule(const QString &id) {
    removeScopedRule(QStringLiteral("everywhere"), QString(), id);
}

void StylesModel::addScopedRule(const QString &scope, const QString &scopeId, const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    QVariantList rules;
    int revision = 0;
    if (!styleRuleScopeState(scope, scopeId, &rules, &revision))
        return;
    if (rules.size() >= 6)
        return;
    if (!prepareMutation())
        return;
    QJsonArray inputs = styleRuleInputsFrom(rules);
    inputs.append(QJsonObject{{QStringLiteral("text"), trimmed}});
    saveStyleRules(scope, scopeId, inputs, revision);
}

void StylesModel::removeScopedRule(const QString &scope, const QString &scopeId, const QString &id) {
    if (id.isEmpty())
        return;
    QVariantList rules;
    int revision = 0;
    if (!styleRuleScopeState(scope, scopeId, &rules, &revision))
        return;
    if (!prepareMutation())
        return;
    QJsonArray inputs;
    for (const QVariant &value : rules) {
        const QVariantMap rule = value.toMap();
        if (rule.value(QStringLiteral("id")).toString() == id)
            continue;
        inputs.append(styleRuleInputsFrom(QVariantList{rule}).at(0));
    }
    saveStyleRules(scope, scopeId, inputs, revision);
}

void StylesModel::setInheritedRule(const QString &bundleId, const QString &ruleId, bool enabled) {
    if (bundleId.trimmed().isEmpty() || ruleId.isEmpty())
        return;
    const QVariantMap app = [&] {
        for (const QVariant &value : m_apps) {
            const QVariantMap candidate = value.toMap();
            if (candidate.value(QStringLiteral("bundleId")).toString().compare(bundleId, Qt::CaseInsensitive) == 0)
                return candidate;
        }
        return QVariantMap();
    }();
    if (app.isEmpty())
        return;
    const QVariantList rules = app.value(QStringLiteral("rules")).toList();
    const int revision = app.value(QStringLiteral("rulesRevision")).toInt();
    const QVariantList currentExcluded = app.value(QStringLiteral("excludedRuleIds")).toList();
    QJsonArray excluded;
    for (const QVariant &value : currentExcluded) {
        const QString id = value.toString();
        if (id == ruleId)
            continue;
        excluded.append(id);
    }
    if (!enabled)
        excluded.append(ruleId);
    if (!prepareMutation())
        return;
    saveStyleRules(QStringLiteral("app"), bundleId, styleRuleInputsFrom(rules), revision, QJsonValue(excluded));
}

bool StylesModel::styleRuleScopeState(const QString &scope, const QString &scopeId, QVariantList *rules,
                                      int *revision) const {
    const QString normalized = Kivi::normalizeStyleRuleScope(scope);
    *rules = QVariantList();
    *revision = 0;
    if (normalized == QLatin1String("everywhere")) {
        *rules = m_everywhereRules;
        *revision = m_everywhereRulesRevision;
        return true;
    }
    if (normalized == QLatin1String("persona")) {
        const QString slug = Kivi::normalizeStylePersonaSlug(scopeId);
        for (const QVariant &value : m_personas) {
            const QVariantMap persona = value.toMap();
            if (persona.value(QStringLiteral("slug")).toString() != slug)
                continue;
            *rules = persona.value(QStringLiteral("rules")).toList();
            *revision = persona.value(QStringLiteral("rulesRevision")).toInt();
            return true;
        }
        return false;
    }
    if (normalized == QLatin1String("app")) {
        for (const QVariant &value : m_apps) {
            const QVariantMap app = value.toMap();
            if (app.value(QStringLiteral("bundleId")).toString().compare(scopeId, Qt::CaseInsensitive) != 0)
                continue;
            *rules = app.value(QStringLiteral("rules")).toList();
            *revision = app.value(QStringLiteral("rulesRevision")).toInt();
            return true;
        }
        return false;
    }
    return false;
}

QJsonArray StylesModel::styleRuleInputsFrom(const QVariantList &rules) const {
    QJsonArray inputs;
    for (const QVariant &value : rules) {
        const QVariantMap rule = value.toMap();
        QJsonObject entry{{QStringLiteral("text"), rule.value(QStringLiteral("text")).toString()}};
        const QString id = rule.value(QStringLiteral("id")).toString();
        if (!id.isEmpty())
            entry.insert(QStringLiteral("id"), id);
        const QString suggestionId = rule.value(QStringLiteral("suggestionId")).toString();
        if (!suggestionId.isEmpty())
            entry.insert(QStringLiteral("suggestionId"), suggestionId);
        inputs.append(entry);
    }
    return inputs;
}

void StylesModel::saveStyleRules(const QString &scope, const QString &scopeId, const QJsonArray &rules,
                                 int revision, const QJsonValue &excludedRuleIds) {
    const QString normalized = Kivi::normalizeStyleRuleScope(scope);
    QJsonObject params{
        {QStringLiteral("rules"), rules},
        {QStringLiteral("baseRevision"), revision},
        {QStringLiteral("scope"), normalized},
    };
    if (normalized == QLatin1String("persona"))
        params.insert(QStringLiteral("scopePersonaSlug"), Kivi::normalizeStylePersonaSlug(scopeId));
    else if (normalized == QLatin1String("app")) {
        params.insert(QStringLiteral("scopeBundleId"), scopeId);
        if (excludedRuleIds.isArray())
            params.insert(QStringLiteral("excludedRuleIds"), excludedRuleIds.toArray());
    }
    mutation(QStringLiteral("styles_save_rules"), params);
}

} // namespace kivi::ui
