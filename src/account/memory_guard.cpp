#include "account/memory_guard.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QSet>

#include <functional>

namespace Kivi {

QStringList personalScopeIds(const QJsonObject &forest) {
    QString root;
    for (const QJsonValue &value : forest.value(QStringLiteral("scope_catalog")).toArray()) {
        const QJsonObject scope = value.toObject();
        if (scope.value(QStringLiteral("scope_type")).toString() == QLatin1String("everywhere")) {
            root = scope.value(QStringLiteral("id")).toString();
            break;
        }
    }
    QStringList personal;
    if (root.isEmpty())
        return personal;
    personal.append(root);
    for (const QJsonValue &value : forest.value(QStringLiteral("scope_catalog")).toArray()) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || personal.contains(id))
            continue;
        for (const QJsonValue &ancestor : scope.value(QStringLiteral("ancestor_scope_node_ids")).toArray()) {
            if (ancestor.toString() == root) {
                personal.append(id);
                break;
            }
        }
    }
    return personal;
}

namespace {

QJsonObject findNode(const QJsonArray &trees, const QString &id, QJsonObject *treeOut = nullptr) {
    for (const QJsonValue &value : trees) {
        const QJsonObject tree = value.toObject();
        const QJsonObject node = tree.value(QStringLiteral("node")).toObject();
        if (node.value(QStringLiteral("id")).toString() == id) {
            if (treeOut)
                *treeOut = tree;
            return node;
        }
        const QJsonObject child = findNode(tree.value(QStringLiteral("children")).toArray(), id, treeOut);
        if (!child.isEmpty())
            return child;
    }
    return {};
}

} // namespace

bool scopesAreReadOnly(const QJsonArray &scopes, const QStringList &personal) {
    for (const QJsonValue &scopeValue : scopes) {
        const QString scopeId = scopeValue.toObject().value(QStringLiteral("scope_node_id")).toString();
        if (!personal.contains(scopeId))
            return true;
    }
    return false;
}

QJsonObject findAliasOwner(const QJsonArray &trees, const QString &aliasId) {
    for (const QJsonValue &value : trees) {
        const QJsonObject tree = value.toObject();
        for (const QJsonValue &aliasValue : tree.value(QStringLiteral("aliases")).toArray()) {
            if (aliasValue.toObject().value(QStringLiteral("id")).toString() == aliasId)
                return tree.value(QStringLiteral("node")).toObject();
        }
        const QJsonObject child = findAliasOwner(tree.value(QStringLiteral("children")).toArray(), aliasId);
        if (!child.isEmpty())
            return child;
    }
    return {};
}

QJsonObject findTombstone(const QJsonObject &forest, const QString &id) {
    for (const QJsonValue &value : forest.value(QStringLiteral("tombstones")).toArray()) {
        const QJsonObject tombstone = value.toObject();
        if (tombstone.value(QStringLiteral("id")).toString() == id)
            return tombstone;
    }
    return {};
}

bool memoryTermIsReadOnly(const QJsonObject &forest, const QString &id) {
    const QJsonObject node = findNode(forest.value(QStringLiteral("trees")).toArray(), id);
    if (node.isEmpty())
        return false;
    return scopesAreReadOnly(node.value(QStringLiteral("scopes")).toArray(), personalScopeIds(forest));
}

MemoryGuardResult checkMemoryMutation(const QJsonObject &forest, const QString &id,
                                      const QString &operation) {
    const QString team = QStringLiteral("Your team shares this term. You can’t change it here.");
    const QString missing = QStringLiteral("The term no longer exists.");
    const QJsonArray trees = forest.value(QStringLiteral("trees")).toArray();
    const QStringList personal = personalScopeIds(forest);
    const QJsonObject node = findNode(trees, id);
    if (!node.isEmpty()) {
        if (scopesAreReadOnly(node.value(QStringLiteral("scopes")).toArray(), personal))
            return {false, team};
        return {true, {}};
    }
    if (operation == QLatin1String("alias")) {
        const QJsonObject owner = findAliasOwner(trees, id);
        if (owner.isEmpty())
            return {false, missing};
        if (scopesAreReadOnly(owner.value(QStringLiteral("scopes")).toArray(), personal))
            return {false, team};
        return {true, {}};
    }
    if (operation == QLatin1String("restore")) {
        const QJsonObject tombstone = findTombstone(forest, id);
        if (tombstone.isEmpty())
            return {false, missing};
        if (scopesAreReadOnly(tombstone.value(QStringLiteral("scopes")).toArray(), personal))
            return {false, team};
        return {true, {}};
    }
    return {false, missing};
}

} // namespace Kivi
