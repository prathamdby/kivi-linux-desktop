#include "account/styles.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QMap>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>

namespace Kivi {

namespace {

QString displayNameFor(const QJsonObject &persona) {
    const QString displayName = persona.value(QStringLiteral("display_name")).toString().trimmed();
    if (!displayName.isEmpty())
        return displayName;
    const QString slug = persona.value(QStringLiteral("slug")).toString();
    if (slug == QLatin1String("global"))
        return QStringLiteral("Other Apps");
    if (slug.startsWith(QLatin1String("custom_"))) {
        QString name = slug.mid(7);
        name.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (!name.isEmpty())
            name[0] = name.at(0).toUpper();
        return name;
    }
    return slug;
}

QVariantList rulesFromJson(const QJsonValue &value) {
    QVariantList rules;
    for (const QJsonValue &entry : value.toArray()) {
        const QJsonObject rule = entry.toObject();
        if (!rule.value(QStringLiteral("applied")).toBool(true)
            || rule.value(QStringLiteral("not_applied")).toBool(false))
            continue;
        rules.append(QVariantMap{
            {QStringLiteral("id"), rule.value(QStringLiteral("id")).toString()},
            {QStringLiteral("text"), rule.value(QStringLiteral("text")).toString()},
            {QStringLiteral("compiled"), rule.value(QStringLiteral("compiled")).toString()},
            {QStringLiteral("applied"), rule.value(QStringLiteral("applied")).toBool(true)},
            {QStringLiteral("notApplied"), rule.value(QStringLiteral("not_applied")).toBool(false)},
            {QStringLiteral("origin"), rule.value(QStringLiteral("origin")).toString(QStringLiteral("typed"))},
            {QStringLiteral("suggestionId"), rule.value(QStringLiteral("suggestion_id")).toString()},
        });
    }
    return rules;
}

QString personaDisplayName(const QJsonObject &persona) {
    return displayNameFor(persona);
}

QString normalizePersonaSlug(const QString &slug) {
    return normalizeStylePersonaSlug(slug);
}

QJsonObject mergeAppFields(QJsonObject app, const QJsonObject &response) {
    if (response.contains(QStringLiteral("name")))
        app.insert(QStringLiteral("name"), response.value(QStringLiteral("name")));
    if (response.contains(QStringLiteral("persona_slug")))
        app.insert(QStringLiteral("persona_slug"),
                   normalizeStylePersonaSlug(response.value(QStringLiteral("persona_slug")).toString()));
    if (response.contains(QStringLiteral("placement")))
        app.insert(QStringLiteral("placement"), response.value(QStringLiteral("placement")));
    if (response.contains(QStringLiteral("use_count")))
        app.insert(QStringLiteral("use_count"), response.value(QStringLiteral("use_count")));
    if (response.contains(QStringLiteral("last_seen_at")))
        app.insert(QStringLiteral("last_seen_at"), response.value(QStringLiteral("last_seen_at")));
    if (response.contains(QStringLiteral("rules")))
        app.insert(QStringLiteral("rules"), response.value(QStringLiteral("rules")));
    if (response.contains(QStringLiteral("rules_revision")))
        app.insert(QStringLiteral("rules_revision"), response.value(QStringLiteral("rules_revision")));
    if (response.contains(QStringLiteral("excluded_rule_ids")))
        app.insert(QStringLiteral("excluded_rule_ids"), response.value(QStringLiteral("excluded_rule_ids")));
    if (response.contains(QStringLiteral("override"))) {
        const QJsonValue overrideValue = response.value(QStringLiteral("override"));
        if (overrideValue.isObject()) {
            QJsonObject override = overrideValue.toObject();
            override.insert(QStringLiteral("card"),
                            normalizeStyleCard(override.value(QStringLiteral("card")).toString()));
            if (override.contains(QStringLiteral("persona_slug")))
                override.insert(QStringLiteral("persona_slug"),
                                normalizeStylePersonaSlug(override.value(QStringLiteral("persona_slug")).toString()));
            app.insert(QStringLiteral("override"), override);
        } else {
            app.insert(QStringLiteral("override"), QJsonValue::Null);
        }
    }
    return app;
}

QJsonObject mergeStyleAppResponse(const QJsonObject &snapshot, const QJsonObject &response,
                                  const QString &bundleId) {
    QJsonObject next = snapshot;
    QJsonArray apps = next.value(QStringLiteral("apps")).toArray();
    bool found = false;
    for (int i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
            continue;
        apps[i] = mergeAppFields(app, response);
        found = true;
        break;
    }
    if (!found) {
        QJsonObject app{
            {QStringLiteral("bundle_id"), bundleId},
            {QStringLiteral("persona_slug"), QStringLiteral("global")},
            {QStringLiteral("placement"), QStringLiteral("assigned")},
            {QStringLiteral("use_count"), 0},
        };
        apps.append(mergeAppFields(app, response));
    }
    next.insert(QStringLiteral("apps"), apps);
    return next;
}

void applyExcludedRuleIds(QJsonObject &snapshot, const QString &bundleId, const QJsonArray &excluded) {
    QJsonArray apps = snapshot.value(QStringLiteral("apps")).toArray();
    for (int i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
            continue;
        app.insert(QStringLiteral("excluded_rule_ids"), excluded);
        apps[i] = app;
        break;
    }
    snapshot.insert(QStringLiteral("apps"), apps);
}

} // namespace

QString normalizeStyleCard(const QString &card) {
    const QString value = card.trimmed().toLower();
    if (value == QLatin1String("formal"))
        return QStringLiteral("formal");
    if (value == QLatin1String("custom") || value == QLatin1String("free_flowing"))
        return QStringLiteral("custom");
    return QStringLiteral("standard");
}

QString normalizeStyleRuleScope(const QString &scope) {
    const QString value = scope.trimmed().toLower();
    if (value == QLatin1String("persona"))
        return QStringLiteral("persona");
    if (value == QLatin1String("app"))
        return QStringLiteral("app");
    return QStringLiteral("everywhere");
}

QString normalizeStylePersonaSlug(const QString &slug) {
    const QString trimmed = slug.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QStringLiteral("default"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("global");
    return trimmed;
}

QJsonObject buildStyleCardRequest(const QString &card) {
    return QJsonObject{{QStringLiteral("active_card"), normalizeStyleCard(card)}};
}

QJsonObject buildStyleRomanizeRequest(bool romanize) {
    return QJsonObject{{QStringLiteral("romanize"), romanize}};
}

QJsonObject buildStyleAppAssignmentRequest(const QString &bundleId, const QString &targetPersonaSlug,
                                           const QString &expectedPersonaSlug) {
    QJsonObject body{
        {QStringLiteral("app_bundle_id"), bundleId},
        {QStringLiteral("target_persona_slug"), normalizePersonaSlug(targetPersonaSlug)},
    };
    if (!expectedPersonaSlug.trimmed().isEmpty())
        body.insert(QStringLiteral("expected_persona_slug"), normalizePersonaSlug(expectedPersonaSlug));
    return body;
}

QJsonObject buildStyleAppOverrideRequest(const QString &bundleId, const QString &personaSlug,
                                         const QString &card) {
    return QJsonObject{
        {QStringLiteral("bundle_id"), bundleId},
        {QStringLiteral("persona_slug"), normalizeStylePersonaSlug(personaSlug)},
        {QStringLiteral("active_card"), normalizeStyleCard(card)},
    };
}

QJsonObject buildStyleAppUndoResetRequest(const QString &bundleId) {
    return QJsonObject{{QStringLiteral("bundle_id"), bundleId}};
}

QJsonObject buildStyleAppApplyToStyleRequest(const QString &bundleId) {
    return QJsonObject{{QStringLiteral("app_bundle_id"), bundleId}};
}

QString styleAppResetPath(const QString &bundleId) {
    return QStringLiteral("v2/persona-styles/app?app_bundle_id=")
           + QString::fromLatin1(QUrl::toPercentEncoding(bundleId));
}

QVariantList stylePersonasFromSnapshot(const QJsonObject &snapshot) {
    QVector<QJsonObject> personas;
    for (const QJsonValue &value : snapshot.value(QStringLiteral("personas")).toArray())
        personas.append(value.toObject());
    std::stable_sort(personas.begin(), personas.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const int left = a.value(QStringLiteral("sort_index")).toInt(0);
        const int right = b.value(QStringLiteral("sort_index")).toInt(0);
        if (left != right)
            return left < right;
        return a.value(QStringLiteral("slug")).toString() < b.value(QStringLiteral("slug")).toString();
    });

    QVariantList result;
    for (const QJsonObject &persona : personas) {
        const QJsonArray rules = persona.value(QStringLiteral("rules")).toArray();
        const QVariantList listedRules = rulesFromJson(rules);
        result.append(QVariantMap{
            {QStringLiteral("slug"), persona.value(QStringLiteral("slug")).toString()},
            {QStringLiteral("displayName"), displayNameFor(persona)},
            {QStringLiteral("isGlobal"), persona.value(QStringLiteral("is_global")).toBool(false)},
            {QStringLiteral("sortIndex"), persona.value(QStringLiteral("sort_index")).toInt(0)},
            {QStringLiteral("activeCard"), normalizeStyleCard(persona.value(QStringLiteral("active_card")).toString())},
            {QStringLiteral("rulesRaw"), persona.value(QStringLiteral("rules_raw")).toString()},
            {QStringLiteral("rulesCompiled"), persona.value(QStringLiteral("rules_compiled")).toString()},
            {QStringLiteral("rulesRevision"), persona.value(QStringLiteral("rules_revision")).toInt(0)},
            {QStringLiteral("rulesCount"), listedRules.size()},
            {QStringLiteral("rules"), listedRules},
        });
    }
    return result;
}

QVariantList styleEverywhereRulesFromSnapshot(const QJsonObject &snapshot) {
    return rulesFromJson(snapshot.value(QStringLiteral("everywhere")).toObject().value(QStringLiteral("rules")));
}

int styleEverywhereRulesRevisionFromSnapshot(const QJsonObject &snapshot) {
    return snapshot.value(QStringLiteral("everywhere")).toObject().value(QStringLiteral("rules_revision")).toInt(0);
}

QVariantList styleAppsFromSnapshot(const QJsonObject &snapshot) {
    QHash<QString, QString> personaNames;
    QHash<QString, QString> personaCards;
    for (const QJsonValue &value : snapshot.value(QStringLiteral("personas")).toArray()) {
        const QJsonObject persona = value.toObject();
        const QString slug = normalizeStylePersonaSlug(persona.value(QStringLiteral("slug")).toString());
        personaNames.insert(slug, personaDisplayName(persona));
        personaCards.insert(slug, normalizeStyleCard(persona.value(QStringLiteral("active_card")).toString()));
    }

    QVector<QJsonObject> apps;
    for (const QJsonValue &value : snapshot.value(QStringLiteral("apps")).toArray())
        apps.append(value.toObject());
    std::stable_sort(apps.begin(), apps.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const qint64 left = a.value(QStringLiteral("use_count")).toInteger(0);
        const qint64 right = b.value(QStringLiteral("use_count")).toInteger(0);
        if (left != right)
            return left > right;
        return a.value(QStringLiteral("bundle_id")).toString().toLower()
               < b.value(QStringLiteral("bundle_id")).toString().toLower();
    });

    QVariantList result;
    for (const QJsonObject &appRef : apps) {
        const QJsonObject app = appRef;
        if (app.value(QStringLiteral("placement")).toString() == QLatin1String("suggested"))
            continue;
        const QString personaSlug =
            normalizePersonaSlug(app.value(QStringLiteral("persona_slug")).toString(QStringLiteral("global")));
        const QString personaCard = personaCards.value(personaSlug, QStringLiteral("standard"));
        const QJsonArray rules = app.value(QStringLiteral("rules")).toArray();
        const QVariantList listedRules = rulesFromJson(rules);
        const QJsonValue overrideValue = app.value(QStringLiteral("override"));
        const bool hasOverride = overrideValue.isObject();

        QVariantMap overrideMap;
        QString overrideCard;
        QString overrideRulesRaw;
        QString overrideRulesCompiled;
        bool overrideRulesNotApplied = false;
        if (hasOverride) {
            const QJsonObject override = overrideValue.toObject();
            overrideCard = normalizeStyleCard(override.value(QStringLiteral("card")).toString());
            overrideRulesRaw = override.value(QStringLiteral("rules_raw")).toString();
            overrideRulesCompiled = override.value(QStringLiteral("rules_compiled")).toString();
            overrideRulesNotApplied = override.value(QStringLiteral("rules_not_applied")).toBool(false);
            overrideMap = override.toVariantMap();
            overrideMap.insert(QStringLiteral("card"), overrideCard);
            overrideMap.insert(QStringLiteral("rulesRaw"), overrideRulesRaw);
            overrideMap.insert(QStringLiteral("rulesCompiled"), overrideRulesCompiled);
            overrideMap.insert(QStringLiteral("rulesNotApplied"), overrideRulesNotApplied);
            overrideMap.insert(QStringLiteral("rulesDropped"),
                               override.value(QStringLiteral("rules_dropped")).toArray().toVariantList());
            overrideMap.insert(QStringLiteral("personaSlug"),
                               normalizePersonaSlug(override.value(QStringLiteral("persona_slug"))
                                                        .toString(QStringLiteral("global"))));
        }

        QVariantList excludedRuleIds;
        for (const QJsonValue &idValue : app.value(QStringLiteral("excluded_rule_ids")).toArray())
            excludedRuleIds.append(idValue.toString());

        const bool hasOwnStyle = hasOverride || !rules.isEmpty() || !excludedRuleIds.isEmpty();
        const QString effectiveCard = hasOverride ? overrideCard : personaCard;
        const bool hasOwnTone = hasOverride && overrideCard != personaCard;
        const bool hasOwnRules = !listedRules.isEmpty() || !overrideRulesRaw.trimmed().isEmpty();

        result.append(QVariantMap{
            {QStringLiteral("bundleId"), app.value(QStringLiteral("bundle_id")).toString()},
            {QStringLiteral("name"), app.value(QStringLiteral("name")).toString()},
            {QStringLiteral("personaSlug"), personaSlug},
            {QStringLiteral("personaName"),
             personaNames.value(personaSlug, personaSlug == QLatin1String("global") ? QStringLiteral("Other Apps")
                                                                                     : personaSlug)},
            {QStringLiteral("personaCard"), personaCard},
            {QStringLiteral("placement"), app.value(QStringLiteral("placement")).toString(QStringLiteral("assigned"))},
            {QStringLiteral("useCount"), app.value(QStringLiteral("use_count")).toInteger(0)},
            {QStringLiteral("lastSeenAt"), app.value(QStringLiteral("last_seen_at")).toString()},
            {QStringLiteral("override"), hasOverride ? QVariant(overrideMap) : QVariant()},
            {QStringLiteral("overrideCard"), overrideCard},
            {QStringLiteral("overrideRulesRaw"), overrideRulesRaw},
            {QStringLiteral("overrideRulesCompiled"), overrideRulesCompiled},
            {QStringLiteral("overrideRulesNotApplied"), overrideRulesNotApplied},
            {QStringLiteral("effectiveCard"), effectiveCard},
            {QStringLiteral("rules"), listedRules},
            {QStringLiteral("rulesCount"), listedRules.size()},
            {QStringLiteral("rulesRevision"), app.value(QStringLiteral("rules_revision")).toInt(0)},
            {QStringLiteral("excludedRuleIds"), excludedRuleIds},
            {QStringLiteral("hasOwnStyle"), hasOwnStyle},
            {QStringLiteral("hasOwnTone"), hasOwnTone},
            {QStringLiteral("hasOwnRules"), hasOwnRules},
        });
    }
    return result;
}

QJsonObject applyStylePersonaResponse(const QJsonObject &snapshot, const QString &slug,
                                      const QJsonObject &response) {
    const QJsonObject personaResponse =
        response.value(QStringLiteral("persona")).isObject() ? response.value(QStringLiteral("persona")).toObject()
                                                             : response;
    QJsonObject next = snapshot;
    QJsonArray personas = next.value(QStringLiteral("personas")).toArray();
    for (int i = 0; i < personas.size(); ++i) {
        QJsonObject persona = personas.at(i).toObject();
        if (persona.value(QStringLiteral("slug")).toString() != slug)
            continue;
        if (personaResponse.contains(QStringLiteral("active_card")))
            persona.insert(QStringLiteral("active_card"),
                           normalizeStyleCard(personaResponse.value(QStringLiteral("active_card")).toString()));
        if (personaResponse.contains(QStringLiteral("display_name")))
            persona.insert(QStringLiteral("display_name"), personaResponse.value(QStringLiteral("display_name")));
        if (personaResponse.contains(QStringLiteral("rules_raw")))
            persona.insert(QStringLiteral("rules_raw"), personaResponse.value(QStringLiteral("rules_raw")));
        if (personaResponse.contains(QStringLiteral("rules_compiled")))
            persona.insert(QStringLiteral("rules_compiled"), personaResponse.value(QStringLiteral("rules_compiled")));
        if (personaResponse.contains(QStringLiteral("rules")))
            persona.insert(QStringLiteral("rules"), personaResponse.value(QStringLiteral("rules")));
        if (personaResponse.contains(QStringLiteral("rules_revision")))
            persona.insert(QStringLiteral("rules_revision"), personaResponse.value(QStringLiteral("rules_revision")));
        personas[i] = persona;
        break;
    }
    next.insert(QStringLiteral("personas"), personas);
    return next;
}

QJsonObject applyStyleAppAssignment(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QString &bundleId, const QString &targetPersonaSlug) {
    const QString assignedSlug =
        normalizePersonaSlug(response.value(QStringLiteral("persona_slug")).toString().isEmpty()
                                 ? targetPersonaSlug
                                 : response.value(QStringLiteral("persona_slug")).toString());
    QJsonObject next = snapshot;
    QJsonArray apps = next.value(QStringLiteral("apps")).toArray();
    bool found = false;
    for (int i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
            continue;
        app.insert(QStringLiteral("persona_slug"), assignedSlug);
        app.insert(QStringLiteral("placement"), QStringLiteral("assigned"));
        apps[i] = app;
        found = true;
        break;
    }
    if (!found) {
        apps.append(QJsonObject{
            {QStringLiteral("bundle_id"), bundleId},
            {QStringLiteral("name"), bundleId},
            {QStringLiteral("persona_slug"), assignedSlug},
            {QStringLiteral("placement"), QStringLiteral("assigned")},
            {QStringLiteral("use_count"), 0},
        });
    }
    next.insert(QStringLiteral("apps"), apps);
    return next;
}

QJsonObject applyStyleAppOverride(const QJsonObject &snapshot, const QJsonObject &response,
                                  const QString &bundleId, const QString &personaSlug,
                                  const QString &card) {
    const QJsonObject appResponse =
        response.value(QStringLiteral("app")).isObject() ? response.value(QStringLiteral("app")).toObject() : response;
    QJsonObject next = mergeStyleAppResponse(snapshot, appResponse, bundleId);
    if (!appResponse.contains(QStringLiteral("override")) && card.trimmed().isEmpty()
        && (personaSlug.trimmed().isEmpty() || appResponse.contains(QStringLiteral("persona_slug"))))
        return next;

    QJsonArray apps = next.value(QStringLiteral("apps")).toArray();
    for (int i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
            continue;
        if (!appResponse.contains(QStringLiteral("persona_slug")) && !personaSlug.trimmed().isEmpty())
            app.insert(QStringLiteral("persona_slug"), normalizeStylePersonaSlug(personaSlug));
        if (!appResponse.contains(QStringLiteral("override")) && !card.trimmed().isEmpty()) {
            QJsonObject override = app.value(QStringLiteral("override")).toObject();
            override.insert(QStringLiteral("card"), normalizeStyleCard(card));
            app.insert(QStringLiteral("override"), override);
        }
        apps[i] = app;
        break;
    }
    next.insert(QStringLiteral("apps"), apps);
    return next;
}

QJsonObject applyStyleAppReset(const QJsonObject &snapshot, const QString &bundleId) {
    QJsonObject next = snapshot;
    QJsonArray apps = next.value(QStringLiteral("apps")).toArray();
    for (int i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
            continue;
        app.insert(QStringLiteral("override"), QJsonValue::Null);
        app.insert(QStringLiteral("rules"), QJsonArray());
        app.insert(QStringLiteral("excluded_rule_ids"), QJsonArray());
        apps[i] = app;
        break;
    }
    next.insert(QStringLiteral("apps"), apps);
    return next;
}

QJsonObject applyStyleRomanize(const QJsonObject &snapshot, bool romanize) {
    QJsonObject next = snapshot;
    next.insert(QStringLiteral("romanize"), romanize);
    return next;
}

QJsonObject buildStyleRulesRequest(const QJsonArray &rules, int baseRevision, bool includeRevision,
                                   const QString &scope, const QString &personaSlug, const QString &bundleId,
                                   const QJsonValue &excludedRuleIds) {
    const QString normalizedScope = normalizeStyleRuleScope(scope);
    QJsonObject body{
        {QStringLiteral("scope"), normalizedScope},
        {QStringLiteral("rules"), rules},
    };
    if (normalizedScope == QLatin1String("persona"))
        body.insert(QStringLiteral("persona_slug"), normalizeStylePersonaSlug(personaSlug));
    else if (normalizedScope == QLatin1String("app"))
        body.insert(QStringLiteral("bundle_id"), bundleId);
    if (includeRevision)
        body.insert(QStringLiteral("base_revision"), baseRevision);
    if (excludedRuleIds.isArray())
        body.insert(QStringLiteral("excluded_rule_ids"), excludedRuleIds.toArray());
    return body;
}

QJsonObject applyStyleRulesResponse(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QJsonArray &submittedRules, int baseRevision) {
    return applyStyleRulesResponse(snapshot, response, submittedRules, baseRevision,
                                   QStringLiteral("everywhere"), QString(), QString());
}

QJsonObject applyStyleRulesResponse(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QJsonArray &submittedRules, int baseRevision,
                                    const QString &scope, const QString &personaSlug,
                                    const QString &bundleId, const QJsonValue &excludedRuleIds) {
    const QString normalizedScope = normalizeStyleRuleScope(scope);
    const QJsonArray rules =
        response.value(QStringLiteral("rules")).isArray() ? response.value(QStringLiteral("rules")).toArray()
                                                          : submittedRules;
    const int revision = response.contains(QStringLiteral("rules_revision"))
                             ? response.value(QStringLiteral("rules_revision")).toInt(baseRevision)
                             : baseRevision;
    QJsonObject next = snapshot;
    if (normalizedScope == QLatin1String("everywhere")) {
        QJsonObject everywhere = next.value(QStringLiteral("everywhere")).toObject();
        everywhere.insert(QStringLiteral("rules"), rules);
        everywhere.insert(QStringLiteral("rules_revision"), revision);
        next.insert(QStringLiteral("everywhere"), everywhere);
    } else if (normalizedScope == QLatin1String("persona")) {
        const QString slug = normalizeStylePersonaSlug(personaSlug);
        QJsonArray personas = next.value(QStringLiteral("personas")).toArray();
        for (int i = 0; i < personas.size(); ++i) {
            QJsonObject persona = personas.at(i).toObject();
            if (normalizeStylePersonaSlug(persona.value(QStringLiteral("slug")).toString()) != slug)
                continue;
            persona.insert(QStringLiteral("rules"), rules);
            persona.insert(QStringLiteral("rules_revision"), revision);
            personas[i] = persona;
            break;
        }
        next.insert(QStringLiteral("personas"), personas);
    } else if (normalizedScope == QLatin1String("app")) {
        QJsonArray apps = next.value(QStringLiteral("apps")).toArray();
        bool updated = false;
        for (int i = 0; i < apps.size(); ++i) {
            QJsonObject app = apps.at(i).toObject();
            if (app.value(QStringLiteral("bundle_id")).toString().compare(bundleId, Qt::CaseInsensitive) != 0)
                continue;
            app.insert(QStringLiteral("rules"), rules);
            app.insert(QStringLiteral("rules_revision"), revision);
            apps[i] = app;
            updated = true;
            break;
        }
        next.insert(QStringLiteral("apps"), apps);
        if (updated && !response.value(QStringLiteral("app")).isObject() && excludedRuleIds.isArray())
            applyExcludedRuleIds(next, bundleId, excludedRuleIds.toArray());
    }

    if (response.value(QStringLiteral("persona")).isObject()) {
        const QJsonObject personaResponse = response.value(QStringLiteral("persona")).toObject();
        const QString slug = normalizedScope == QLatin1String("persona") && !personaSlug.trimmed().isEmpty()
                                 ? personaSlug
                                 : personaResponse.value(QStringLiteral("slug")).toString();
        next = applyStylePersonaResponse(next, normalizeStylePersonaSlug(slug), personaResponse);
    }
    if (response.value(QStringLiteral("app")).isObject()) {
        const QJsonObject appResponse = response.value(QStringLiteral("app")).toObject();
        const QString appBundleId = normalizedScope == QLatin1String("app") && !bundleId.trimmed().isEmpty()
                                        ? bundleId
                                        : appResponse.value(QStringLiteral("bundle_id")).toString();
        if (!appBundleId.trimmed().isEmpty())
            next = mergeStyleAppResponse(next, appResponse, appBundleId);
    }
    return next;
}

} // namespace Kivi
