#pragma once

#include "account/privacy_policy.h"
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
    enum class Saving { Nothing, Retention, OrgPolicy, Deletion };

    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override;

    QJsonObject state() const;
    void adopt(const QJsonObject &remote);
    void reread(std::function<void(bool read)> done);
    bool stillFirstReading(const Reply &reply) const;
    // Queues a save, marked as under way while it runs.
    void save(Saving what, Job job, Reply reply);
    void sendOrgPolicy(std::optional<bool> enforceZdr, std::optional<bool> privacyMode, const Finish &finish);
    void confirmOrgPolicy(const QJsonObject &saved, std::optional<bool> enforceZdr, const Finish &finish);
    void changeDeletion(bool schedule, Reply reply);
    Outcome recordDeletion(bool schedule, const QJsonObject &response);

    AccountScope m_scope;
    QString m_authUrl;
    DeletionLedger &m_ledger;
    DeletionCoordinator &m_deletions;
    PrivacyPolicy m_policy;
    QJsonValue m_pendingDeletion = QJsonValue::Null;
    QJsonValue m_completedDeletion = QJsonValue::Null;
    Saving m_saving = Saving::Nothing;
};

} // namespace kivi::account
