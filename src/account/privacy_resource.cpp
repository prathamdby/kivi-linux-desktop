#include "account/privacy_resource.h"

#include "account/deletion_coordinator.h"
#include "account/privacy.h"

namespace kivi::account {

PrivacyResource::PrivacyResource(KiviApi &api, const AccountScope &scope, const QString &authUrl,
                                 DeletionLedger &ledger, DeletionCoordinator &deletions)
    : Resource(api), m_scope(scope), m_authUrl(authUrl), m_ledger(ledger), m_deletions(deletions) {}

void PrivacyResource::adopt(const QJsonObject &remote, bool roleKnown, bool canEdit, const QString &orgName) {
    Kivi::OrgRoleInfo role;
    role.known = roleKnown;
    role.canEdit = canEdit;
    role.orgName = orgName;
    m_state = Kivi::normalizePrivacyState(remote, role);
    markLoaded();
    m_deletions.applyPrivacyReply(m_scope, m_state);
}

void PrivacyResource::read(const Finish &finish) {
    send("GET", QStringLiteral("v1/privacy-settings"), std::nullopt,
         [this, finish](bool ok, int, const QJsonDocument &document, const Message &error) {
             if (!ok) {
                 finish({false, {}, error});
                 return;
             }
             const QJsonObject remote = document.object();
             const QString orgId = remote.value(QStringLiteral("org_policy")).toObject()
                                       .value(QStringLiteral("org_id")).toString();
             // The role decides who may edit; without it the page is read only.
             send("GET", m_authUrl + QStringLiteral("api/v2/me/orgs-with-workspaces"), std::nullopt,
                  [this, finish, remote, orgId](bool found, int, const QJsonDocument &orgs, const Message &) {
                      const Kivi::OrgRoleInfo role =
                          found ? Kivi::orgRoleFromOrganizations(orgs, orgId) : Kivi::OrgRoleInfo();
                      adopt(remote, role.known, role.canEdit, role.orgName);
                      finish({true, remote, {}});
                  });
         });
}

bool PrivacyResource::ready(const Reply &reply) const {
    if (loaded())
        return true;
    reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Privacy settings are still loading. Try again."), {}, {}});
    return false;
}

void PrivacyResource::setRetention(bool enabled, Reply reply) {
    if (!ready(reply))
        return;
    change(request("PUT", QStringLiteral("v1/privacy-settings"), Kivi::buildRetentionSettingsRequest(enabled),
                   [this](int, const QJsonObject &remote) {
                       adopt(remote, stateFlag("orgRoleKnown"), stateFlag("orgCanEdit"),
                             m_state.value(QStringLiteral("orgName")).toString());
                       return Outcome{true, remote, {}};
                   }),
           std::move(reply));
}

void PrivacyResource::changeDeletion(bool schedule, Reply reply) {
    if (!ready(reply))
        return;
    const auto confirm = [this, schedule](int, const QJsonObject &response) {
        const auto refuse = [](const char *why) { return Outcome{false, {}, {why, {}, {}}}; };
        const QJsonObject deletion = Kivi::normalizeDeletionRequest(response);
        const auto text = [&deletion](const char *key) { return deletion.value(QLatin1String(key)).toString(); };
        if (text("id").isEmpty()
            || text("status") != (schedule ? QStringLiteral("pending") : QStringLiteral("cancelled"))
            || (!text("userId").isEmpty() && text("userId") != m_scope.userId))
            return refuse(QT_TRANSLATE_NOOP("Kivi", "Kivi did not confirm the deletion request."));
        bool recorded = false;
        if (schedule) {
            QDateTime purgeAt;
            if (!DeletionLedger::parseUtcStrict(text("purgeAt"), &purgeAt))
                return refuse(QT_TRANSLATE_NOOP("Kivi", "Kivi did not confirm when the deletion will run."));
            recorded = m_ledger.recordScheduled(m_scope.userId, text("id"), purgeAt, text("orgId"),
                                                text("workspaceId"));
        } else {
            recorded = m_ledger.recordCancelled(m_scope.userId);
        }
        if (!recorded)
            return refuse(QT_TRANSLATE_NOOP("Kivi", "The server saved your change, but this PC couldn't record it. History was kept. Refresh to try again."));
        m_state.insert(QStringLiteral("pendingDeletion"),
                       schedule ? QJsonValue(deletion) : QJsonValue(QJsonValue::Null));
        return Outcome{true, response, {}};
    };
    change(
        [this, schedule, confirm](const Finish &finish) {
            // Nothing is sent that this machine couldn't afterwards record.
            if (m_scope.userId.isEmpty() || !m_ledger.recordPreflight(m_scope.userId)) {
                finish({false, {}, {QT_TRANSLATE_NOOP("Kivi", "Your change wasn't sent because this PC couldn't record it. History was kept. Try again."), {}, {}}});
                return;
            }
            request(schedule ? "POST" : "DELETE", QStringLiteral("v1/privacy-settings/deletion-request"),
                    schedule ? std::optional<QJsonObject>(QJsonObject()) : std::nullopt, confirm)(finish);
        },
        std::move(reply));
}

void PrivacyResource::setOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> privacyMode, Reply reply) {
    if (!ready(reply))
        return;
    const char *why = nullptr;
    if (!stateFlag("orgRoleKnown"))
        why = QT_TRANSLATE_NOOP("Kivi", "Organization permissions couldn't be verified. Try opening this page again.");
    else if (!stateFlag("orgCanEdit"))
        why = QT_TRANSLATE_NOOP("Kivi", "Only an organization owner can change this.");
    else if (!stateFlag("orgPolicyKnown"))
        why = QT_TRANSLATE_NOOP("Kivi", "Organization policy couldn't be verified. Reopen this page before relying on this setting.");
    else if (!enforceZdr && !privacyMode)
        why = QT_TRANSLATE_NOOP("Kivi", "Missing organization policy change.");
    if (why) {
        reply(false, {}, {why, {}, {}});
        return;
    }
    change(request("PUT", QStringLiteral("v1/org/privacy-policy"), Kivi::buildOrgPolicyRequest(enforceZdr, privacyMode),
                   [this](int, const QJsonObject &policy) {
                       m_state = Kivi::applyOrgPolicyUpdate(m_state, policy);
                       markLoaded();
                       return Outcome{true, policy, {}};
                   }),
           std::move(reply));
}

void PrivacyResource::addFields(QJsonObject &event) const {
    event.insert(QStringLiteral("state"), m_state);
    event.insert(QStringLiteral("localWarning"), m_deletions.localWarning().english());
}

} // namespace kivi::account
