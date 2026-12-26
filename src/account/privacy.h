#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace Kivi {

struct OrgRoleInfo {
    bool known = false;
    bool canEdit = false;
    QString orgName;
};

// Reads the signed-in user's role from Sarvam's orgs-with-workspaces payload.
OrgRoleInfo orgRoleFromOrganizations(const QJsonDocument &document, const QString &preferredOrgId);

// Normalizes ContentDeletionRequestWire. Returns an empty object when the
// payload is missing or has no identity.
QJsonObject normalizeDeletionRequest(const QJsonObject &request);

QJsonObject buildRetentionSettingsRequest(bool dataRetentionEnabled);
QJsonObject buildOrgPolicyRequest(std::optional<bool> enforceZdr, std::optional<bool> privacyMode);

} // namespace Kivi
