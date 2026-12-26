#include "account/privacy.h"

#include <QJsonArray>
#include <QJsonValue>

namespace Kivi {

OrgRoleInfo orgRoleFromOrganizations(const QJsonDocument &document, const QString &preferredOrgId) {
    QJsonArray organizations;
    if (document.isArray()) {
        organizations = document.array();
    } else if (document.isObject()) {
        const QJsonObject root = document.object();
        organizations = root.value(QStringLiteral("orgs")).toArray();
        if (organizations.isEmpty())
            organizations = root.value(QStringLiteral("organizations")).toArray();
    }
    if (organizations.isEmpty())
        return {};

    QJsonObject chosen;
    QJsonObject defaultOrg;
    for (const QJsonValue &value : organizations) {
        const QJsonObject org = value.toObject();
        if (org.isEmpty())
            continue;
        if (defaultOrg.isEmpty() && org.value(QStringLiteral("is_default")).toBool(false))
            defaultOrg = org;
        if (!preferredOrgId.isEmpty()
            && org.value(QStringLiteral("org_id")).toString().compare(preferredOrgId, Qt::CaseInsensitive) == 0) {
            chosen = org;
            break;
        }
    }
    if (!preferredOrgId.isEmpty() && chosen.isEmpty())
        return {};
    if (chosen.isEmpty())
        chosen = defaultOrg;
    if (chosen.isEmpty())
        chosen = organizations.first().toObject();
    if (chosen.isEmpty())
        return {};

    OrgRoleInfo role;
    role.orgName = chosen.value(QStringLiteral("name")).toString();
    const QString roleName = chosen.value(QStringLiteral("role")).toString().trimmed().toLower();
    if (roleName == QLatin1String("owner")) {
        role.known = true;
        role.canEdit = true;
    } else if (roleName == QLatin1String("member") || roleName == QLatin1String("admin")) {
        role.known = true;
        role.canEdit = false;
    }
    return role;
}

QJsonObject normalizeDeletionRequest(const QJsonObject &request) {
    if (request.isEmpty())
        return {};
    const QString id = request.value(QStringLiteral("id")).toString();
    const QString status = request.value(QStringLiteral("status")).toString();
    if (id.isEmpty() && status.isEmpty())
        return {};
    return QJsonObject{
        {QStringLiteral("id"), id},
        {QStringLiteral("userId"), request.value(QStringLiteral("user_id")).toString()},
        {QStringLiteral("orgId"), request.value(QStringLiteral("org_id")).toString()},
        {QStringLiteral("workspaceId"), request.value(QStringLiteral("workspace_id")).toString()},
        {QStringLiteral("requestedAt"), request.value(QStringLiteral("requested_at")).toString()},
        {QStringLiteral("purgeAt"), request.value(QStringLiteral("purge_at")).toString()},
        {QStringLiteral("completedAt"), request.value(QStringLiteral("completed_at")).toString()},
        {QStringLiteral("status"), status},
    };
}

QJsonObject buildRetentionSettingsRequest(bool dataRetentionEnabled) {
    return QJsonObject{{QStringLiteral("data_retention_enabled"), dataRetentionEnabled}};
}

QJsonObject buildOrgPolicyRequest(std::optional<bool> enforceZdr, std::optional<bool> privacyMode) {
    QJsonObject body;
    if (enforceZdr.has_value())
        body.insert(QStringLiteral("enforce_zdr"), *enforceZdr);
    if (privacyMode.has_value()) {
        body.insert(QStringLiteral("privacy_mode"), *privacyMode);
        body.insert(QStringLiteral("enforce_privacy_mode"), *privacyMode);
    }
    return body;
}

} // namespace Kivi
