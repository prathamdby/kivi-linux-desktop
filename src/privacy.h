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

// Converts Kivi's /v1/privacy-settings response into the flat state consumed
// by the daemon, Backend, and QML.
QJsonObject normalizePrivacyState(const QJsonObject &remote, const OrgRoleInfo &role);

// Applies the OrgPrivacyPolicyWire returned by PUT /v1/org/privacy-policy.
QJsonObject applyOrgPolicyUpdate(const QJsonObject &state, const QJsonObject &orgPolicy);

// Normalizes ContentDeletionRequestWire. Returns an empty object when the
// payload is missing or has no identity.
QJsonObject normalizeDeletionRequest(const QJsonObject &request);

QJsonObject buildRetentionSettingsRequest(bool dataRetentionEnabled);
QJsonObject buildOrgPolicyRequest(std::optional<bool> enforceZdr, std::optional<bool> privacyMode);

QString privacyErrorText(const QString &serverMessage);

} // namespace Kivi
