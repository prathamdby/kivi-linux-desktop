#include "ui/models/stylerows.h"

#include "core/style_names.h"

#include <QHash>
#include <QJsonArray>

#include <algorithm>

namespace kivi::ui {

namespace {

QString displayName(const QJsonObject &persona) {
    const QString given = persona.value(QStringLiteral("display_name")).toString().trimmed();
    if (!given.isEmpty())
        return given;
    const QString slug = persona.value(QStringLiteral("slug")).toString();
    if (slug == QLatin1String("global"))
        return QStringLiteral("Other Apps");
    if (!slug.startsWith(QLatin1String("custom_")))
        return slug;
    QString name = slug.mid(7).replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!name.isEmpty())
        name[0] = name.at(0).toUpper();
    return name;
}

// Rules the server refused are not listed.
QVariantList ruleRows(const QJsonValue &rules) {
    QVariantList rows;
    for (const QJsonValue &value : rules.toArray()) {
        const QJsonObject rule = value.toObject();
        const bool applied = rule.value(QStringLiteral("applied")).toBool(true);
        const bool notApplied = rule.value(QStringLiteral("not_applied")).toBool(false);
        if (!applied || notApplied)
            continue;
        rows.append(QVariantMap{
            {QStringLiteral("id"), rule.value(QStringLiteral("id")).toString()},
            {QStringLiteral("text"), rule.value(QStringLiteral("text")).toString()},
            {QStringLiteral("compiled"), rule.value(QStringLiteral("compiled")).toString()},
            {QStringLiteral("applied"), applied},
            {QStringLiteral("notApplied"), notApplied},
            {QStringLiteral("origin"), rule.value(QStringLiteral("origin")).toString(QStringLiteral("typed"))},
            {QStringLiteral("suggestionId"), rule.value(QStringLiteral("suggestion_id")).toString()},
        });
    }
    return rows;
}

QList<QJsonObject> objects(const QJsonValue &array) {
    QList<QJsonObject> list;
    for (const QJsonValue &value : array.toArray())
        list.append(value.toObject());
    return list;
}

QString personaSlug(const QJsonObject &object, const QString &key) {
    return Kivi::normalizeStylePersonaSlug(object.value(key).toString(QStringLiteral("global")));
}

struct Persona {
    QString name, card;
};

QVariantMap appRow(const QJsonObject &app, const QHash<QString, Persona> &personas) {
    const QString slug = personaSlug(app, QStringLiteral("persona_slug"));
    const Persona persona = personas.value(
        slug, Persona{slug == QLatin1String("global") ? QStringLiteral("Other Apps") : slug,
                      QStringLiteral("standard")});
    const QJsonValue overrideValue = app.value(QStringLiteral("override"));
    const bool hasOverride = overrideValue.isObject();
    const QJsonObject own = overrideValue.toObject();
    const QString ownCard =
        hasOverride ? Kivi::normalizeStyleCard(own.value(QStringLiteral("card")).toString()) : QString();
    const QString ownRulesRaw = own.value(QStringLiteral("rules_raw")).toString();
    const QString ownRulesCompiled = own.value(QStringLiteral("rules_compiled")).toString();
    const bool ownRulesNotApplied = own.value(QStringLiteral("rules_not_applied")).toBool(false);

    QVariant overrideRow;
    if (hasOverride) {
        QVariantMap map = own.toVariantMap();
        map.insert(QStringLiteral("card"), ownCard);
        map.insert(QStringLiteral("rulesRaw"), ownRulesRaw);
        map.insert(QStringLiteral("rulesCompiled"), ownRulesCompiled);
        map.insert(QStringLiteral("rulesNotApplied"), ownRulesNotApplied);
        map.insert(QStringLiteral("rulesDropped"),
                   own.value(QStringLiteral("rules_dropped")).toArray().toVariantList());
        map.insert(QStringLiteral("personaSlug"), personaSlug(own, QStringLiteral("persona_slug")));
        overrideRow = map;
    }

    const QJsonArray rules = app.value(QStringLiteral("rules")).toArray();
    const QVariantList listed = ruleRows(rules);
    QVariantList excluded;
    for (const QJsonValue &id : app.value(QStringLiteral("excluded_rule_ids")).toArray())
        excluded.append(id.toString());

    return QVariantMap{
        {QStringLiteral("bundleId"), app.value(QStringLiteral("bundle_id")).toString()},
        {QStringLiteral("name"), app.value(QStringLiteral("name")).toString()},
        {QStringLiteral("personaSlug"), slug},
        {QStringLiteral("personaName"), persona.name},
        {QStringLiteral("personaCard"), persona.card},
        {QStringLiteral("placement"),
         app.value(QStringLiteral("placement")).toString(QStringLiteral("assigned"))},
        {QStringLiteral("useCount"), app.value(QStringLiteral("use_count")).toInteger()},
        {QStringLiteral("lastSeenAt"), app.value(QStringLiteral("last_seen_at")).toString()},
        {QStringLiteral("override"), overrideRow},
        {QStringLiteral("overrideCard"), ownCard},
        {QStringLiteral("overrideRulesRaw"), ownRulesRaw},
        {QStringLiteral("overrideRulesCompiled"), ownRulesCompiled},
        {QStringLiteral("overrideRulesNotApplied"), ownRulesNotApplied},
        {QStringLiteral("effectiveCard"), hasOverride ? ownCard : persona.card},
        {QStringLiteral("rules"), listed},
        {QStringLiteral("rulesCount"), listed.size()},
        {QStringLiteral("rulesRevision"), app.value(QStringLiteral("rules_revision")).toInt()},
        {QStringLiteral("excludedRuleIds"), excluded},
        {QStringLiteral("hasOwnStyle"), hasOverride || !rules.isEmpty() || !excluded.isEmpty()},
        {QStringLiteral("hasOwnTone"), hasOverride && ownCard != persona.card},
        {QStringLiteral("hasOwnRules"), !listed.isEmpty() || !ownRulesRaw.trimmed().isEmpty()},
    };
}

} // namespace

QVariantList personaRows(const QJsonObject &snapshot) {
    QList<QJsonObject> personas = objects(snapshot.value(QStringLiteral("personas")));
    const auto order = [](const QJsonObject &persona) {
        return std::pair(persona.value(QStringLiteral("sort_index")).toInt(),
                         persona.value(QStringLiteral("slug")).toString());
    };
    std::stable_sort(personas.begin(), personas.end(),
                     [&](const QJsonObject &a, const QJsonObject &b) { return order(a) < order(b); });

    QVariantList rows;
    for (const QJsonObject &persona : std::as_const(personas)) {
        const QVariantList rules = ruleRows(persona.value(QStringLiteral("rules")));
        rows.append(QVariantMap{
            {QStringLiteral("slug"), persona.value(QStringLiteral("slug")).toString()},
            {QStringLiteral("displayName"), displayName(persona)},
            {QStringLiteral("isGlobal"), persona.value(QStringLiteral("is_global")).toBool(false)},
            {QStringLiteral("sortIndex"), persona.value(QStringLiteral("sort_index")).toInt()},
            {QStringLiteral("activeCard"),
             Kivi::normalizeStyleCard(persona.value(QStringLiteral("active_card")).toString())},
            {QStringLiteral("rulesRaw"), persona.value(QStringLiteral("rules_raw")).toString()},
            {QStringLiteral("rulesCompiled"), persona.value(QStringLiteral("rules_compiled")).toString()},
            {QStringLiteral("rulesRevision"), persona.value(QStringLiteral("rules_revision")).toInt()},
            {QStringLiteral("rulesCount"), rules.size()},
            {QStringLiteral("rules"), rules},
        });
    }
    return rows;
}

QVariantList styledAppRows(const QJsonObject &snapshot) {
    QHash<QString, Persona> personas;
    for (const QJsonObject &persona : objects(snapshot.value(QStringLiteral("personas")))) {
        personas.insert(
            Kivi::normalizeStylePersonaSlug(persona.value(QStringLiteral("slug")).toString()),
            Persona{displayName(persona),
                    Kivi::normalizeStyleCard(persona.value(QStringLiteral("active_card")).toString())});
    }

    QList<QJsonObject> apps = objects(snapshot.value(QStringLiteral("apps")));
    std::stable_sort(apps.begin(), apps.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const qint64 left = a.value(QStringLiteral("use_count")).toInteger();
        const qint64 right = b.value(QStringLiteral("use_count")).toInteger();
        if (left != right)
            return left > right;
        return a.value(QStringLiteral("bundle_id")).toString().toLower()
               < b.value(QStringLiteral("bundle_id")).toString().toLower();
    });

    QVariantList rows;
    for (const QJsonObject &app : std::as_const(apps)) {
        if (app.value(QStringLiteral("placement")).toString() != QLatin1String("suggested"))
            rows.append(appRow(app, personas));
    }
    return rows;
}

QVariantList everywhereRuleRows(const QJsonObject &snapshot) {
    return ruleRows(snapshot.value(QStringLiteral("everywhere")).toObject().value(QStringLiteral("rules")));
}

} // namespace kivi::ui
