#pragma once

#include "account/privacy.h"

#include <QJsonObject>

#include <optional>

namespace kivi::account {

// Retention and the organisation's policy as this machine believes them, and
// whether each can be relied on. A copy is what a refused save goes back to.
class PrivacyPolicy {
public:
    // The server's privacy settings, which settle everything they hold.
    void adopt(const QJsonObject &remote);
    void setRole(const Kivi::OrgRoleInfo &role) { m_role = role; }

    void sendRetention(bool enabled);
    // Not in force until the server confirms it.
    void sendOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> trainingOptOut);
    // The organisation policy the server says it saved.
    void confirmOrgPolicy(const QJsonObject &saved, bool changedZdr);
    // The server may or may not have applied what was sent.
    void doubtOrgPolicy();

    bool canEditOrg() const { return m_role.canEdit && m_orgPolicyKnown; }
    bool matches(std::optional<bool> enforceZdr, std::optional<bool> trainingOptOut) const;
    // The keys of the privacy event's state. Nothing unreliable is reported as on.
    QJsonObject state() const;

private:
    void readOrgPolicy(const QJsonObject &policy);

    Kivi::OrgRoleInfo m_role;
    QString m_orgId;
    bool m_privacyMode = false;
    bool m_enforcedByOrg = false;
    bool m_retention = true;
    bool m_retentionKnown = true;
    bool m_orgPolicyKnown = false;
    bool m_enforceZdr = false;
    bool m_enforcePrivacyMode = false;
    bool m_trainingOptOut = false;
    bool m_serverZdr = false;
};

} // namespace kivi::account
