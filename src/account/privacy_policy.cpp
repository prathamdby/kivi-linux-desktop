#include "account/privacy_policy.h"

#include <QJsonValue>

namespace kivi::account {

void PrivacyPolicy::readOrgPolicy(const QJsonObject &policy) {
    m_enforceZdr = policy.value(QLatin1String("enforce_zdr")).toBool();
    m_enforcePrivacyMode = policy.value(QLatin1String("enforce_privacy_mode")).toBool();
    m_trainingOptOut = policy.value(QLatin1String("privacy_mode")).toBool(m_enforcePrivacyMode);
    const QString orgId = policy.value(QLatin1String("org_id")).toString();
    if (!orgId.isEmpty())
        m_orgId = orgId;
    m_orgPolicyKnown = true;
}

void PrivacyPolicy::adopt(const QJsonObject &remote) {
    m_privacyMode = remote.value(QLatin1String("privacy_mode")).toBool();
    m_enforcedByOrg = remote.value(QLatin1String("enforced_by_org")).toBool();
    m_retention = remote.value(QLatin1String("data_retention_enabled")).toBool(true);
    m_retentionKnown = true;
    m_orgId.clear();
    readOrgPolicy(remote.value(QLatin1String("org_policy")).toObject());
    m_serverZdr = remote.value(QLatin1String("zdr_active")).toBool();
}

void PrivacyPolicy::sendRetention(bool enabled) {
    m_retention = enabled;
    m_retentionKnown = true;
}

void PrivacyPolicy::sendOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> trainingOptOut) {
    m_enforceZdr = enforceZdr.value_or(m_enforceZdr);
    m_trainingOptOut = trainingOptOut.value_or(m_trainingOptOut);
    m_orgPolicyKnown = false;
    m_serverZdr = false;
    if (enforceZdr)
        m_retentionKnown = false;
}

void PrivacyPolicy::confirmOrgPolicy(const QJsonObject &saved, bool changedZdr) {
    readOrgPolicy(saved);
    if (m_enforceZdr) {
        m_retention = false;
        m_retentionKnown = true;
    } else if (changedZdr) {
        m_retentionKnown = false;
    }
}

void PrivacyPolicy::doubtOrgPolicy() {
    m_orgPolicyKnown = false;
    m_retentionKnown = false;
    m_retention = false;
}

bool PrivacyPolicy::matches(std::optional<bool> enforceZdr, std::optional<bool> trainingOptOut) const {
    return enforceZdr.value_or(m_enforceZdr) == m_enforceZdr
           && trainingOptOut.value_or(m_trainingOptOut) == m_trainingOptOut;
}

QJsonObject PrivacyPolicy::state() const {
    const bool enforceZdr = m_orgPolicyKnown && m_enforceZdr;
    const bool trainingOptOut = m_orgPolicyKnown && m_trainingOptOut;
    const bool retention = !m_retentionKnown || (!enforceZdr && m_retention);
    const bool zdr = m_retentionKnown && m_orgPolicyKnown
                     && (m_serverZdr || enforceZdr || (trainingOptOut && !m_retention));
    return {
        {QStringLiteral("privacyMode"), m_privacyMode},
        {QStringLiteral("enforcedByOrg"), m_enforcedByOrg},
        {QStringLiteral("dataRetentionEnabled"), retention},
        {QStringLiteral("retentionKnown"), m_retentionKnown},
        {QStringLiteral("orgPolicyKnown"), m_orgPolicyKnown},
        {QStringLiteral("enforceZdr"), enforceZdr},
        {QStringLiteral("enforcePrivacyMode"), m_orgPolicyKnown && m_enforcePrivacyMode},
        {QStringLiteral("trainingOptOut"), trainingOptOut},
        {QStringLiteral("zdrActive"), zdr},
        {QStringLiteral("orgId"), m_orgId},
        {QStringLiteral("orgName"), m_role.orgName},
        {QStringLiteral("orgRoleKnown"), m_role.known},
        {QStringLiteral("orgCanEdit"), canEditOrg()},
    };
}

} // namespace kivi::account
