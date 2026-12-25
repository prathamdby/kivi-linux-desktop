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

bool memoryTermIsReadOnly(const QJsonObject &forest, const QString &id) {
    const QJsonObject node = findNode(forest.value(QStringLiteral("trees")).toArray(), id);
    if (node.isEmpty())
        return false;
    const QStringList personal = personalScopeIds(forest);
    for (const QJsonValue &scopeValue : node.value(QStringLiteral("scopes")).toArray()) {
        const QString scopeId = scopeValue.toObject().value(QStringLiteral("scope_node_id")).toString();
        if (!scopeId.isEmpty() && !personal.contains(scopeId))
            return true;
    }
    return false;
}

MemoryGuardResult checkMemoryMutation(const QJsonObject &forest, const QString &id,
                                      const QString &operation) {
    Q_UNUSED(operation);
    const QJsonObject node = findNode(forest.value(QStringLiteral("trees")).toArray(), id);
    if (node.isEmpty())
        return {false, QStringLiteral("The term no longer exists.")};
    if (memoryTermIsReadOnly(forest, id))
        return {false, QStringLiteral("Your team shares this term. You can’t change it here.")};
    return {true, {}};
}

} // namespace Kivi
