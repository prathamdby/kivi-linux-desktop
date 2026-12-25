#pragma once

#include "account/resource.h"

class DeletionLedger;

namespace kivi::account {

class DeletionCoordinator;

// Data retention, scheduled deletion and the organisation's policy. A read also
// delivers receipts of completed deletions, which are acted on here.
class PrivacyResource : public Resource {
    Q_OBJECT

public:
    PrivacyResource(KiviApi &api, const AccountScope &scope, const QString &authUrl, DeletionLedger &ledger,
                    DeletionCoordinator &deletions);

    void setRetention(bool enabled, Reply reply);
    void scheduleDeletion(Reply reply) { changeDeletion(true, std::move(reply)); }
    void cancelDeletion(Reply reply) { changeDeletion(false, std::move(reply)); }
    // Only the values that are given are changed.
    void setOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> privacyMode, Reply reply);

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override { m_state = {}; }

    bool ready(const Reply &reply) const;
    bool stateFlag(const char *key) const { return m_state.value(QLatin1String(key)).toBool(); }
    void adopt(const QJsonObject &remote, bool roleKnown, bool canEdit, const QString &orgName);
    void changeDeletion(bool schedule, Reply reply);

    AccountScope m_scope;
    QString m_authUrl;
    DeletionLedger &m_ledger;
    DeletionCoordinator &m_deletions;
    QJsonObject m_state;
};

} // namespace kivi::account
