#include "account/privacy.h"

#include <QJsonArray>
#include <QJsonValue>

namespace Kivi {

namespace {

bool boolValue(const QJsonObject &object, const char *key, bool fallback = false) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isBool() ? value.toBool() : fallback;
}

QJsonObject deletionObject(const QJsonValue &value) {
    if (!value.isObject())
        return {};
    const QJsonObject normalized = normalizeDeletionRequest(value.toObject());
    return normalized;
}

} // namespace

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

QJsonObject normalizePrivacyState(const QJsonObject &remote, const OrgRoleInfo &role) {
    const QJsonObject orgPolicy = remote.value(QStringLiteral("org_policy")).toObject();
    // A successful privacy-settings fetch is authoritative even when no
    // organization policy object exists yet; defaults represent no policy.
    const bool orgPolicyKnown = true;
    const bool enforceZdr = boolValue(orgPolicy, "enforce_zdr", false);
    const bool enforcePrivacyMode = boolValue(orgPolicy, "enforce_privacy_mode", false);
    const QJsonValue privacyPolicyValue = orgPolicy.value(QStringLiteral("privacy_mode"));
    const bool trainingOptOut = privacyPolicyValue.isBool() ? privacyPolicyValue.toBool() : enforcePrivacyMode;
    const bool dataRetentionEnabled = boolValue(remote, "data_retention_enabled", true);
    const bool fallbackZdr = enforceZdr || (trainingOptOut && !dataRetentionEnabled);
    const QJsonValue zdrValue = remote.value(QStringLiteral("zdr_active"));
    const bool zdrActive = (zdrValue.isBool() && zdrValue.toBool()) || fallbackZdr;

    QJsonObject state{
        {QStringLiteral("privacyMode"), boolValue(remote, "privacy_mode", false)},
        {QStringLiteral("dataRetentionEnabled"), dataRetentionEnabled},
        {QStringLiteral("zdrActive"), zdrActive},
        {QStringLiteral("enforcedByOrg"), boolValue(remote, "enforced_by_org", false)},
        {QStringLiteral("trainingOptOut"), trainingOptOut},
        {QStringLiteral("enforceZdr"), enforceZdr},
        {QStringLiteral("enforcePrivacyMode"), enforcePrivacyMode},
        {QStringLiteral("orgPolicyKnown"), orgPolicyKnown},
        {QStringLiteral("orgId"), orgPolicy.value(QStringLiteral("org_id")).toString()},
        {QStringLiteral("orgName"), role.orgName},
        {QStringLiteral("orgRoleKnown"), role.known},
        {QStringLiteral("orgCanEdit"), role.canEdit},
    };
    const QJsonObject pending = deletionObject(remote.value(QStringLiteral("pending_deletion")));
    const QJsonObject completed = deletionObject(remote.value(QStringLiteral("latest_completed_deletion")));
    state.insert(QStringLiteral("pendingDeletion"), pending.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(pending));
    state.insert(QStringLiteral("latestCompletedDeletion"),
                 completed.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(completed));
    return state;
}

QJsonObject applyOrgPolicyUpdate(const QJsonObject &state, const QJsonObject &orgPolicy) {
    QJsonObject next = state;
    const bool enforceZdr = boolValue(orgPolicy, "enforce_zdr", false);
    const bool enforcePrivacyMode = boolValue(orgPolicy, "enforce_privacy_mode", false);
    const QJsonValue privacyPolicyValue = orgPolicy.value(QStringLiteral("privacy_mode"));
    const bool trainingOptOut = privacyPolicyValue.isBool() ? privacyPolicyValue.toBool() : enforcePrivacyMode;
    const bool dataRetentionEnabled = enforceZdr ? false : next.value(QStringLiteral("dataRetentionEnabled")).toBool(true);
    const bool zdrActive = enforceZdr || (trainingOptOut && !dataRetentionEnabled);

    next.insert(QStringLiteral("dataRetentionEnabled"), dataRetentionEnabled);
    next.insert(QStringLiteral("enforceZdr"), enforceZdr);
    next.insert(QStringLiteral("enforcePrivacyMode"), enforcePrivacyMode);
    next.insert(QStringLiteral("trainingOptOut"), trainingOptOut);
    next.insert(QStringLiteral("zdrActive"), zdrActive);
    next.insert(QStringLiteral("orgPolicyKnown"), true);
    const QString orgId = orgPolicy.value(QStringLiteral("org_id")).toString();
    if (!orgId.isEmpty())
        next.insert(QStringLiteral("orgId"), orgId);
    return next;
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

QString privacyErrorText(const QString &serverMessage) {
    const QString text = serverMessage.trimmed();
    if (!text.isEmpty())
        return text;
    return QStringLiteral("Kivi could not update your privacy settings.");
}

} // namespace Kivi
