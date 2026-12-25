#include "ui/models/stylesmodel.h"

#include "core/style_names.h"
#include "ui/models/stylerows.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

StylesModel::StylesModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, tr("Sign in to manage styles."), true, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("styles"))
            applyEvent(unwrapEvent(payload));
    });
}

void StylesModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject snapshot = payload.value(QStringLiteral("snapshot")).toObject();
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    setLoading(payload.value(QStringLiteral("loading")).toBool(false));
    setError(errorText(payload));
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

void StylesModel::clearAccountData() {
    setLoading(false);
    setError(QString());
    m_undoResetBundleId.clear();
    m_undoResetAvailable = false;
}

void StylesModel::refresh() {
    setError(QString());
    QString offline;
    if (unavailable(offline)) {
        m_loaded = false;
        setLoading(false);
        setError(offline);
        emit changed();
        return;
    }
    if (!signedIn()) {
        applyEvent(QJsonObject{{QStringLiteral("snapshot"), QJsonObject()},
                               {QStringLiteral("loaded"), false},
                               {QStringLiteral("loading"), false},
                               {QStringLiteral("error"), QString()}});
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("styles_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

void StylesModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

void StylesModel::setRomanize(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        beginChange();
        return;
    }
    m_romanize = enabled;
    if (!beginChange())
        return;
    mutation(QStringLiteral("styles_set_romanize"), {{QStringLiteral("enabled"), enabled}});
}

void StylesModel::setPersonaCard(const QString &slug, const QString &card) {
    if (!beginChange())
        return;
    mutation(QStringLiteral("styles_set_persona_card"),
             {{QStringLiteral("slug"), slug}, {QStringLiteral("card"), card}});
}

void StylesModel::assignApp(const QString &bundleId, const QString &personaSlug,
                            const QString &expectedPersonaSlug) {
    if (!beginChange())
        return;
    mutation(QStringLiteral("styles_assign_app"),
             {{QStringLiteral("bundleId"), bundleId},
              {QStringLiteral("personaSlug"), personaSlug},
              {QStringLiteral("expectedPersonaSlug"), expectedPersonaSlug}});
}

void StylesModel::setAppTone(const QString &bundleId, const QString &personaSlug, const QString &card) {
    if (bundleId.trimmed().isEmpty() || personaSlug.trimmed().isEmpty())
        return;
    if (!beginChange())
        return;
    mutation(QStringLiteral("styles_set_app_tone"),
             {{QStringLiteral("bundleId"), bundleId},
              {QStringLiteral("personaSlug"), Kivi::normalizeStylePersonaSlug(personaSlug)},
              {QStringLiteral("card"), Kivi::normalizeStyleCard(card)}});
}

void StylesModel::resetApp(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !beginChange())
        return;
    mutation(QStringLiteral("styles_reset_app"), {{QStringLiteral("bundleId"), bundleId}});
}

void StylesModel::undoAppReset(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !beginChange())
        return;
    mutation(QStringLiteral("styles_undo_app_reset"), {{QStringLiteral("bundleId"), bundleId}});
}

void StylesModel::applyAppToStyle(const QString &bundleId) {
    if (bundleId.trimmed().isEmpty() || !beginChange())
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
    const std::optional<StyleRuleScope> scopeState = styleRuleScopeState(scope, scopeId);
    if (!scopeState || scopeState->rules.size() >= 6)
        return;
    if (!beginChange())
        return;
    QJsonArray inputs = styleRuleInputsFrom(scopeState->rules);
    inputs.append(QJsonObject{{QStringLiteral("text"), trimmed}});
    saveStyleRules(scope, scopeId, inputs, scopeState->revision);
}

void StylesModel::removeScopedRule(const QString &scope, const QString &scopeId, const QString &id) {
    if (id.isEmpty())
        return;
    const std::optional<StyleRuleScope> scopeState = styleRuleScopeState(scope, scopeId);
    if (!scopeState)
        return;
    if (!beginChange())
        return;
    QJsonArray inputs;
    for (const QVariant &value : scopeState->rules) {
        const QVariantMap rule = value.toMap();
        if (rule.value(QStringLiteral("id")).toString() == id)
            continue;
        inputs.append(styleRuleInputsFrom(QVariantList{rule}).at(0));
    }
    saveStyleRules(scope, scopeId, inputs, scopeState->revision);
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
    if (!beginChange())
        return;
    saveStyleRules(QStringLiteral("app"), bundleId, styleRuleInputsFrom(rules), revision, QJsonValue(excluded));
}

std::optional<StylesModel::StyleRuleScope> StylesModel::styleRuleScopeState(const QString &scope,
                                                                               const QString &scopeId) const {
    const QString normalized = Kivi::normalizeStyleRuleScope(scope);
    if (normalized == QLatin1String("everywhere"))
        return StyleRuleScope{m_everywhereRules, m_everywhereRulesRevision};
    if (normalized == QLatin1String("persona")) {
        const QString slug = Kivi::normalizeStylePersonaSlug(scopeId);
        for (const QVariant &value : m_personas) {
            const QVariantMap persona = value.toMap();
            if (persona.value(QStringLiteral("slug")).toString() != slug)
                continue;
            return StyleRuleScope{persona.value(QStringLiteral("rules")).toList(),
                                  persona.value(QStringLiteral("rulesRevision")).toInt()};
        }
        return std::nullopt;
    }
    if (normalized == QLatin1String("app")) {
        for (const QVariant &value : m_apps) {
            const QVariantMap app = value.toMap();
            if (app.value(QStringLiteral("bundleId")).toString().compare(scopeId, Qt::CaseInsensitive) != 0)
                continue;
            return StyleRuleScope{app.value(QStringLiteral("rules")).toList(),
                                  app.value(QStringLiteral("rulesRevision")).toInt()};
        }
    }
    return std::nullopt;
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
