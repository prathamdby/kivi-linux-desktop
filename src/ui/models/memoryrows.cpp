#include "ui/models/memoryrows.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QStringList>

namespace kivi::ui {

namespace {

// The everywhere scope, or the first non-empty id when the catalog has none,
// and everything listed under it, belongs to the person.
QString rootScope(const QJsonArray &catalog) {
    QString first;
    for (const QJsonValue &value : catalog) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (first.isEmpty())
            first = id;
        if (scope.value(QStringLiteral("scope_type")).toString() == QLatin1String("everywhere"))
            return id;
    }
    return first;
}

bool listedUnder(const QJsonArray &ancestors, const QString &root) {
    for (const QJsonValue &ancestor : ancestors) {
        if (ancestor.toString() == root)
            return true;
    }
    return false;
}

QSet<QString> personalScopes(const QJsonObject &forest) {
    const QJsonArray catalog = forest.value(QStringLiteral("scope_catalog")).toArray();
    const QString root = rootScope(catalog);
    QSet<QString> personal;
    for (const QJsonValue &value : catalog) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        if (id == root || listedUnder(scope.value(QStringLiteral("ancestor_scope_node_ids")).toArray(), root))
            personal.insert(id);
    }
    return personal;
}

QString scopeNames(const QJsonObject &object) {
    QStringList names;
    for (const QJsonValue &scope : object.value(QStringLiteral("scopes")).toArray()) {
        const QString name = scope.toObject().value(QStringLiteral("display_name")).toString().trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names.append(name);
    }
    return names.join(QStringLiteral(", "));
}

class Forest {
public:
    Forest(const QJsonObject &forest, bool wordsOnly)
        : m_wordsOnly(wordsOnly), m_personalScopes(personalScopes(forest)) {
        const QJsonArray terms = forest.value(QStringLiteral("dictionary_metadata")).toObject()
                                     .value(QStringLiteral("terms")).toArray();
        for (const QJsonValue &value : terms) {
            const QJsonObject term = value.toObject();
            const QString id = term.value(QStringLiteral("object_id")).toString();
            if (!m_metadata.contains(id))
                m_metadata.insert(id, term);
        }
        walk(forest.value(QStringLiteral("trees")).toArray());
    }

    QVariantList rows() const { return m_rows; }

private:
    void walk(const QJsonArray &trees) {
        for (const QJsonValue &value : trees) {
            const QJsonObject tree = value.toObject();
            add(tree);
            walk(tree.value(QStringLiteral("children")).toArray());
        }
    }

    void add(const QJsonObject &tree) {
        const QJsonObject node = tree.value(QStringLiteral("node")).toObject();
        const QString state = node.value(QStringLiteral("state")).toString(QStringLiteral("active"));
        const QString kind = node.value(QStringLiteral("kind")).toString();
        if (m_wordsOnly && (state != QLatin1String("active") || kind == QLatin1String("suppression")))
            return;

        QVariantList aliases;
        QVariantList wrongForms;
        for (const QJsonValue &value : tree.value(QStringLiteral("aliases")).toArray()) {
            const QJsonObject alias = value.toObject();
            const QString heardForm = alias.value(QStringLiteral("heard_form")).toString().trimmed();
            if (heardForm.isEmpty())
                continue;
            const bool generated =
                alias.value(QStringLiteral("alias_source")).toString() == QLatin1String("generated");
            const QVariantMap row{{QStringLiteral("id"), alias.value(QStringLiteral("id")).toString()},
                                  {QStringLiteral("heardForm"), heardForm},
                                  {QStringLiteral("generated"), generated}};
            aliases.append(row);
            const bool active = alias.value(QStringLiteral("state")).toString(QStringLiteral("active"))
                                == QLatin1String("active");
            if (active && !generated)
                wrongForms.append(row);
        }

        bool readOnly = false;
        for (const QJsonValue &scope : node.value(QStringLiteral("scopes")).toArray()) {
            const QString id = scope.toObject().value(QStringLiteral("scope_node_id")).toString();
            readOnly = readOnly || (!id.isEmpty() && !m_personalScopes.contains(id));
        }

        const QString id = node.value(QStringLiteral("id")).toString();
        const QJsonObject metadata = m_metadata.value(id);
        const QJsonArray categories = metadata.value(QStringLiteral("categories")).toArray();
        m_rows.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("canonicalWords"), node.value(QStringLiteral("canonical_words")).toString()},
            {QStringLiteral("description"), node.value(QStringLiteral("description")).toString()},
            {QStringLiteral("state"), state},
            {QStringLiteral("origin"), node.value(QStringLiteral("origin")).toString()},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("learningEnabled"), node.value(QStringLiteral("learning_enabled")).toBool(true)},
            {QStringLiteral("readOnly"), readOnly},
            {QStringLiteral("scopeNames"), scopeNames(node)},
            {QStringLiteral("categories"), categories.toVariantList()},
            {QStringLiteral("category"),
             categories.isEmpty() ? QStringLiteral("other") : categories.first().toString()},
            {QStringLiteral("usage"), metadata.value(QStringLiteral("usage_count")).toInt()},
            {QStringLiteral("createdAt"), node.value(QStringLiteral("created_at")).toString()},
            {QStringLiteral("wrongForms"), wrongForms},
            {QStringLiteral("aliases"), aliases},
        });
    }

    bool m_wordsOnly;
    QSet<QString> m_personalScopes;
    QHash<QString, QJsonObject> m_metadata;
    QVariantList m_rows;
};

} // namespace

QVariantList dictionaryRows(const QJsonObject &forest) {
    return Forest(forest, true).rows();
}

QVariantList memoryRows(const QJsonObject &forest) {
    return Forest(forest, false).rows();
}

QVariantList tombstoneRows(const QJsonObject &forest) {
    QVariantList rows;
    for (const QJsonValue &value : forest.value(QStringLiteral("tombstones")).toArray()) {
        const QJsonObject tombstone = value.toObject();
        rows.append(QVariantMap{
            {QStringLiteral("id"), tombstone.value(QStringLiteral("id")).toString()},
            {QStringLiteral("canonicalWords"), tombstone.value(QStringLiteral("canonical_words")).toString()},
            {QStringLiteral("description"), tombstone.value(QStringLiteral("description")).toString()},
            {QStringLiteral("reason"), tombstone.value(QStringLiteral("reason")).toString()},
            {QStringLiteral("learningEnabled"),
             tombstone.value(QStringLiteral("learning_enabled")).toBool(true)},
            {QStringLiteral("scopeNames"), scopeNames(tombstone)},
            {QStringLiteral("createdAt"), tombstone.value(QStringLiteral("created_at")).toString()},
        });
    }
    return rows;
}

} // namespace kivi::ui
