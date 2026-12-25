#include "account/memory.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QSet>

#include <functional>

namespace Kivi {

namespace {

QJsonArray categoryArray(const QString &category) {
    const QString normalized = category.trimmed().toLower();
    if (normalized.isEmpty() || normalized == QLatin1String("other"))
        return QJsonArray();
    return QJsonArray{normalized};
}

QString categoryLabel(const QJsonArray &categories) {
    return categories.isEmpty() ? QStringLiteral("other") : categories.at(0).toString();
}

bool isKnownMemoryCategory(const QString &category) {
    static const QSet<QString> known{
        QStringLiteral("people"),          QStringLiteral("entities"),
        QStringLiteral("slang_and_acronyms"), QStringLiteral("technical_terms"),
        QStringLiteral("places"),          QStringLiteral("contact_details"),
    };
    return known.contains(category);
}

QStringList scopeDisplayNames(const QJsonValue &scopesValue) {
    QStringList names;
    for (const QJsonValue &scopeValue : scopesValue.toArray()) {
        const QString name = scopeValue.toObject().value(QStringLiteral("display_name")).toString().trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names.append(name);
    }
    return names;
}

QJsonObject metadataFor(const QJsonObject &forest, const QString &id) {
    const QJsonArray terms = forest.value(QStringLiteral("dictionary_metadata")).toObject()
                                 .value(QStringLiteral("terms")).toArray();
    for (const QJsonValue &value : terms) {
        const QJsonObject term = value.toObject();
        if (term.value(QStringLiteral("object_id")).toString() == id)
            return term;
    }
    return {};
}

QVector<QVariantMap> flattenTrees(const QJsonObject &forest, bool dictionaryOnly) {
    QSet<QString> personalScopes;
    const QString rootScope = everywhereScopeId(forest);
    for (const QJsonValue &value : forest.value(QStringLiteral("scope_catalog")).toArray()) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        bool personal = id == rootScope;
        if (!personal) {
            for (const QJsonValue &ancestor : scope.value(QStringLiteral("ancestor_scope_node_ids")).toArray()) {
                if (ancestor.toString() == rootScope) {
                    personal = true;
                    break;
                }
            }
        }
        if (personal)
            personalScopes.insert(id);
    }

    QVector<QVariantMap> items;
    std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &trees) {
        for (const QJsonValue &treeValue : trees) {
            const QJsonObject tree = treeValue.toObject();
            const QJsonObject node = tree.value(QStringLiteral("node")).toObject();
            const QString state = node.value(QStringLiteral("state")).toString(QStringLiteral("active"));
            const QString kind = node.value(QStringLiteral("kind")).toString();
            const bool active = state == QLatin1String("active") && kind != QLatin1String("suppression");
            if (!dictionaryOnly || active) {
                const QString id = node.value(QStringLiteral("id")).toString();
                const QJsonObject metadata = metadataFor(forest, id);
                const QJsonArray categories = metadata.value(QStringLiteral("categories")).toArray();

                QVariantList aliases;
                QVariantList wrongForms;
                for (const QJsonValue &aliasValue : tree.value(QStringLiteral("aliases")).toArray()) {
                    const QJsonObject alias = aliasValue.toObject();
                    const QString heardForm = alias.value(QStringLiteral("heard_form")).toString().trimmed();
                    if (heardForm.isEmpty())
                        continue;
                    const QJsonValue aliasState = alias.value(QStringLiteral("state"));
                    const bool aliasActive = !aliasState.isString()
                                             || aliasState.toString() == QLatin1String("active");
                    const bool generated = alias.value(QStringLiteral("alias_source")).toString()
                                           == QLatin1String("generated");
                    QVariantMap entry{
                        {QStringLiteral("id"), alias.value(QStringLiteral("id")).toString()},
                        {QStringLiteral("heardForm"), heardForm},
                        {QStringLiteral("generated"), generated},
                    };
                    aliases.append(entry);
                    if (aliasActive && !generated)
                        wrongForms.append(entry);
                }

                bool readOnly = false;
                for (const QJsonValue &scopeValue : node.value(QStringLiteral("scopes")).toArray()) {
                    const QString scopeId = scopeValue.toObject().value(QStringLiteral("scope_node_id")).toString();
                    if (!scopeId.isEmpty() && !personalScopes.contains(scopeId)) {
                        readOnly = true;
                        break;
                    }
                }

                const QStringList scopeNames = scopeDisplayNames(node.value(QStringLiteral("scopes")));
                items.append(QVariantMap{
                    {QStringLiteral("id"), id},
                    {QStringLiteral("canonicalWords"), node.value(QStringLiteral("canonical_words")).toString()},
                    {QStringLiteral("description"), node.value(QStringLiteral("description")).toString()},
                    {QStringLiteral("state"), state},
                    {QStringLiteral("origin"), node.value(QStringLiteral("origin")).toString()},
                    {QStringLiteral("kind"), kind},
                    {QStringLiteral("learningEnabled"), node.value(QStringLiteral("learning_enabled")).toBool(true)},
                    {QStringLiteral("readOnly"), readOnly},
                    {QStringLiteral("scopeNames"), scopeNames.join(QStringLiteral(", "))},
                    {QStringLiteral("categories"), categories.toVariantList()},
                    {QStringLiteral("category"), categoryLabel(categories)},
                    {QStringLiteral("usage"), metadata.value(QStringLiteral("usage_count")).toInt(0)},
                    {QStringLiteral("createdAt"), node.value(QStringLiteral("created_at")).toString()},
                    {QStringLiteral("wrongForms"), wrongForms},
                    {QStringLiteral("aliases"), aliases},
                });
            }
            walk(tree.value(QStringLiteral("children")).toArray());
        }
    };
    walk(forest.value(QStringLiteral("trees")).toArray());
    return items;
}

} // namespace

QString everywhereScopeId(const QJsonObject &forest) {
    const QJsonArray scopes = forest.value(QStringLiteral("scope_catalog")).toArray();
    QString first;
    for (const QJsonValue &value : scopes) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (first.isEmpty())
            first = id;
        if (scope.value(QStringLiteral("scope_type")).toString() == QLatin1String("everywhere"))
            return id;
    }
    return first;
}

QJsonObject buildCreateMemoryRequest(const QString &creationId, const QString &word,
                                     const QString &description, const QString &category,
                                     const QString &scopeId, const QString &heardForm) {
    QJsonObject body{
        {QStringLiteral("creation_id"), creationId},
        {QStringLiteral("canonical_words"), word},
        {QStringLiteral("description"), description.isEmpty() ? word : description},
        {QStringLiteral("scope_refs"), QJsonArray{scopeId}},
        {QStringLiteral("learning_enabled"), true},
        {QStringLiteral("categories"), categoryArray(category)},
    };
    if (!heardForm.isEmpty()) {
        body.insert(QStringLiteral("heard_aliases"),
                    QJsonArray{buildCreateAliasRequest(QUuid::createUuid().toString(QUuid::WithoutBraces), heardForm)});
    }
    return body;
}

QJsonObject buildEditMemoryRequest(const QString &word, const QString &description,
                                   const QString &category,
                                   const QJsonArray &preservedCategories) {
    const QJsonArray categories =
        preservedCategories.isEmpty() ? categoryArray(category) : preservedCategories;
    return QJsonObject{
        {QStringLiteral("canonical_words"), word},
        {QStringLiteral("description"), description.isEmpty() ? word : description},
        {QStringLiteral("categories"), categories},
    };
}

QJsonArray resolvedMemoryEditCategories(const QJsonObject &forest, const QString &id,
                                        const QString &requestedCategory) {
    const QJsonArray existing = metadataFor(forest, id).value(QStringLiteral("categories")).toArray();
    const QString requested = requestedCategory.trimmed().toLower();
    if (!existing.isEmpty()) {
        bool keepAll = existing.size() > 1 || requested.isEmpty();
        if (!keepAll) {
            keepAll = requested == existing.at(0).toString().trimmed().toLower();
            if (!keepAll) {
                for (const QJsonValue &value : existing) {
                    const QString category = value.toString().trimmed().toLower();
                    if (category.isEmpty() || category == QLatin1String("other")
                        || !isKnownMemoryCategory(category)) {
                        keepAll = true;
                        break;
                    }
                }
            }
        }
        if (keepAll)
            return existing;
    }
    return categoryArray(requested);
}

QJsonObject buildCreateAliasRequest(const QString &creationId, const QString &heardForm) {
    return QJsonObject{
        {QStringLiteral("creation_id"), creationId},
        {QStringLiteral("heard_form"), heardForm},
    };
}

QVariantList dictionaryTermsFromForest(const QJsonObject &forest) {
    QVariantList list;
    for (const QVariantMap &item : flattenTrees(forest, true))
        list.append(item);
    return list;
}

QVariantList memoryItemsFromForest(const QJsonObject &forest) {
    QVariantList list;
    for (const QVariantMap &item : flattenTrees(forest, false))
        list.append(item);
    return list;
}

QVariantList memoryTombstonesFromForest(const QJsonObject &forest) {
    QVariantList list;
    for (const QJsonValue &value : forest.value(QStringLiteral("tombstones")).toArray()) {
        const QJsonObject tombstone = value.toObject();
        list.append(QVariantMap{
            {QStringLiteral("id"), tombstone.value(QStringLiteral("id")).toString()},
            {QStringLiteral("canonicalWords"), tombstone.value(QStringLiteral("canonical_words")).toString()},
            {QStringLiteral("description"), tombstone.value(QStringLiteral("description")).toString()},
            {QStringLiteral("reason"), tombstone.value(QStringLiteral("reason")).toString()},
            {QStringLiteral("learningEnabled"), tombstone.value(QStringLiteral("learning_enabled")).toBool(true)},
            {QStringLiteral("scopeNames"), scopeDisplayNames(tombstone.value(QStringLiteral("scopes"))).join(QStringLiteral(", "))},
            {QStringLiteral("createdAt"), tombstone.value(QStringLiteral("created_at")).toString()},
        });
    }
    return list;
}

} // namespace Kivi
