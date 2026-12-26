#include "account/privacy_resource.h"

#include "account/deletion_coordinator.h"
#include "account/privacy_save_error.h"

namespace kivi::account {

namespace {

const auto kPrivacyPath = QStringLiteral("v1/privacy-settings");

Message saveError(int status, const QJsonObject &body) {
    return privacySaveError(status, body, status == 0 && deviceIsOffline());
}

QJsonValue deletionValue(const QJsonValue &remote) {
    const QJsonObject deletion = Kivi::normalizeDeletionRequest(remote.toObject());
    return deletion.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(deletion);
}

// An answer that can't be read is the server's problem.
int failedStatus(bool ok, int status) {
    return ok ? 500 : status;
}

} // namespace

PrivacyResource::PrivacyResource(KiviApi &api, const AccountScope &scope, const QString &authUrl,
                                 DeletionLedger &ledger, DeletionCoordinator &deletions)
    : Resource(api), m_scope(scope), m_authUrl(authUrl), m_ledger(ledger), m_deletions(deletions) {}

QJsonObject PrivacyResource::state() const {
    QJsonObject state = m_policy.state();
    state.insert(QStringLiteral("pendingDeletion"), m_pendingDeletion);
    state.insert(QStringLiteral("latestCompletedDeletion"), m_completedDeletion);
    state.insert(QStringLiteral("saving"), m_saving != Saving::Nothing);
    state.insert(QStringLiteral("deletionChanging"), m_saving == Saving::Deletion);
    return state;
}

void PrivacyResource::addFields(QJsonObject &event) const {
    event.insert(QStringLiteral("state"), state());
    event.insert(QStringLiteral("localWarning"), m_deletions.localWarning().english());
}

void PrivacyResource::forget() {
    m_policy = {};
    m_pendingDeletion = QJsonValue::Null;
    m_completedDeletion = QJsonValue::Null;
    m_saving = Saving::Nothing;
}

void PrivacyResource::adopt(const QJsonObject &remote) {
    m_policy.adopt(remote);
    m_pendingDeletion = deletionValue(remote.value(QStringLiteral("pending_deletion")));
    m_completedDeletion = deletionValue(remote.value(QStringLiteral("latest_completed_deletion")));
    markLoaded();
    m_deletions.applyPrivacyReply(m_scope, state());
}

void PrivacyResource::reread(std::function<void(bool)> done) {
    send("GET", kPrivacyPath, std::nullopt,
         [this, done = std::move(done)](bool ok, int, const QJsonDocument &document, const Message &) {
             const bool read = ok && document.isObject();
             if (read)
                 adopt(document.object());
             done(read);
         });
}

void PrivacyResource::read(const Finish &finish) {
    send("GET", kPrivacyPath, std::nullopt,
         [this, finish](bool ok, int, const QJsonDocument &document, const Message &error) {
             if (!ok) {
                 finish({false, {}, error});
                 return;
             }
             const QJsonObject remote = document.object();
             // The role decides who may edit; without it the page is read only.
             send("GET", m_authUrl + QStringLiteral("api/v2/me/orgs-with-workspaces"), std::nullopt,
                  [this, finish, remote](bool found, int, const QJsonDocument &orgs, const Message &) {
                      m_policy.setRole(found && !m_scope.orgId.isEmpty()
                                           ? Kivi::orgRoleFromOrganizations(orgs, m_scope.orgId)
                                           : Kivi::OrgRoleInfo());
                      adopt(remote);
                      finish({true, remote, {}});
                  });
         });
}

// What is queued behind a read waits for it anyway; this only keeps a change
// from being made against a page that has shown nothing yet.
bool PrivacyResource::stillFirstReading(const Reply &reply) const {
    if (loaded() || !loading())
        return false;
    reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Privacy settings are still loading. Try again.")});
    return true;
}

void PrivacyResource::save(Saving what, Job job, Reply reply) {
    change(
        [this, what, job = std::move(job)](const Finish &finish) {
            m_saving = what;
            job([this, finish](const Outcome &outcome) {
                m_saving = Saving::Nothing;
                finish(outcome);
            });
        },
        std::move(reply));
}

void PrivacyResource::setRetention(bool enabled, Reply reply) {
    if (stillFirstReading(reply))
        return;
    const auto job = [this, enabled](const Finish &finish) {
        const PrivacyPolicy before = m_policy;
        m_policy.sendRetention(enabled);
        send("PUT", kPrivacyPath, Kivi::buildRetentionSettingsRequest(enabled),
             [this, finish, before](bool ok, int status, const QJsonDocument &document, const Message &) {
                 if (!ok || !document.isObject()) {
                     m_policy = before;
                     finish({false, {}, saveError(failedStatus(ok, status), document.object())});
                     return;
                 }
                 adopt(document.object());
                 finish({true, document.object(), {}});
             });
        emit changed();
    };
    save(Saving::Retention, job, std::move(reply));
}

void PrivacyResource::setOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> privacyMode, Reply reply) {
    if (stillFirstReading(reply))
        return;
    if (!m_policy.canEditOrg()) {
        reply(false, {}, saveError(403, {}));
        return;
    }
    if (!enforceZdr && !privacyMode) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing organization policy change.")});
        return;
    }
    const auto job = [this, enforceZdr, privacyMode](const Finish &finish) {
        sendOrgPolicy(enforceZdr, privacyMode, finish);
    };
    save(Saving::OrgPolicy, job, std::move(reply));
}

void PrivacyResource::sendOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> privacyMode,
                                    const Finish &finish) {
    const PrivacyPolicy before = m_policy;
    m_policy.sendOrgPolicy(enforceZdr, privacyMode);
    send("PUT", QStringLiteral("v1/org/privacy-policy"), Kivi::buildOrgPolicyRequest(enforceZdr, privacyMode),
         [this, finish, before, enforceZdr, privacyMode](bool ok, int status, const QJsonDocument &document,
                                                         const Message &) {
             if (ok && document.isObject()) {
                 confirmOrgPolicy(document.object(), enforceZdr, finish);
                 return;
             }
             const Message why = saveError(failedStatus(ok, status), document.object());
             const bool refused = !ok && status >= 400 && status < 500 && status != 408;
             if (refused) {
                 m_policy = before;
                 finish({false, {}, why});
                 return;
             }
             // It may have been applied: believe only what the server says now.
             m_policy.doubtOrgPolicy();
             reread([this, finish, why, enforceZdr, privacyMode](bool read) {
                 if (read && m_policy.matches(enforceZdr, privacyMode))
                     finish({true, {}, {}});
                 else
                     finish({false, {}, why});
             });
             emit changed();
         });
    emit changed();
}

void PrivacyResource::confirmOrgPolicy(const QJsonObject &saved, std::optional<bool> enforceZdr,
                                       const Finish &finish) {
    m_policy.confirmOrgPolicy(saved, enforceZdr.has_value());
    reread([finish, saved, enforceZdr](bool read) {
        if (!read && enforceZdr == false)
            finish({false, {}, {QT_TRANSLATE_NOOP("Kivi", "Server retention couldn't be verified. Reopen this page before relying on this setting.")}});
        else
            finish({true, saved, {}});
    });
    emit changed();
}

void PrivacyResource::changeDeletion(bool schedule, Reply reply) {
    if (stillFirstReading(reply))
        return;
    const auto job = [this, schedule](const Finish &finish) {
        // Nothing is sent that this machine couldn't afterwards record.
        if (m_scope.userId.isEmpty() || !m_ledger.recordPreflight(m_scope.userId)) {
            finish({false, {}, {QT_TRANSLATE_NOOP("Kivi", "Your change wasn't sent because this PC couldn't record it. History was kept. Try again.")}});
            return;
        }
        send(schedule ? "POST" : "DELETE", kPrivacyPath + QStringLiteral("/deletion-request"),
             schedule ? std::optional<QJsonObject>(QJsonObject()) : std::nullopt,
             [this, schedule, finish](bool ok, int status, const QJsonDocument &document, const Message &) {
                 if (ok)
                     finish(recordDeletion(schedule, document.object()));
                 else
                     finish({false, {}, saveError(status, document.object())});
             });
        emit changed();
    };
    save(Saving::Deletion, job, std::move(reply));
}

PrivacyResource::Outcome PrivacyResource::recordDeletion(bool schedule, const QJsonObject &response) {
    const Outcome unconfirmed{false, {}, saveError(500, {})};
    const QJsonObject deletion = Kivi::normalizeDeletionRequest(response);
    const auto text = [&deletion](const char *key) { return deletion.value(QLatin1String(key)).toString(); };
    if (text("id").isEmpty() || text("status") != (schedule ? QStringLiteral("pending") : QStringLiteral("cancelled"))
        || (!text("userId").isEmpty() && text("userId") != m_scope.userId))
        return unconfirmed;
    bool recorded = false;
    if (schedule) {
        QDateTime purgeAt;
        if (!DeletionLedger::parseUtcStrict(text("purgeAt"), &purgeAt))
            return unconfirmed;
        recorded = m_ledger.recordScheduled(m_scope.userId, text("id"), purgeAt, text("orgId"), text("workspaceId"));
    } else {
        recorded = m_ledger.recordCancelled(m_scope.userId);
    }
    if (!recorded)
        return {false, {}, {QT_TRANSLATE_NOOP("Kivi", "The server saved your change, but this PC couldn't record it. History was kept. Refresh to try again.")}};
    m_pendingDeletion = schedule ? QJsonValue(deletion) : QJsonValue(QJsonValue::Null);
    return {true, response, {}};
}

} // namespace kivi::account
