#pragma once

#include "ui/models/model.h"

namespace kivi::ui {

class PrivacyModel : public Model {
    Q_OBJECT
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString localWarning READ localWarning NOTIFY changed)
    Q_PROPERTY(bool mode READ mode NOTIFY changed)
    Q_PROPERTY(bool dataRetentionEnabled READ dataRetentionEnabled NOTIFY changed)
    Q_PROPERTY(bool zdrActive READ zdrActive NOTIFY changed)
    Q_PROPERTY(bool enforcedByOrg READ enforcedByOrg NOTIFY changed)
    Q_PROPERTY(bool orgTrainingOptOut READ orgTrainingOptOut NOTIFY changed)
    Q_PROPERTY(bool orgEnforceZdr READ orgEnforceZdr NOTIFY changed)
    Q_PROPERTY(bool orgRoleKnown READ orgRoleKnown NOTIFY changed)
    Q_PROPERTY(bool orgCanEdit READ orgCanEdit NOTIFY changed)
    Q_PROPERTY(bool orgPolicyKnown READ orgPolicyKnown NOTIFY changed)
    Q_PROPERTY(QString orgName READ orgName NOTIFY changed)
    Q_PROPERTY(QString pendingDeletionId READ pendingDeletionId NOTIFY changed)
    Q_PROPERTY(QString pendingDeletionPurgeAt READ pendingDeletionPurgeAt NOTIFY changed)
    Q_PROPERTY(QString latestCompletedDeletionAt READ latestCompletedDeletionAt NOTIFY changed)

public:
    explicit PrivacyModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    bool loaded() const { return m_loaded; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    QString localWarning() const { return m_localWarning; }
    bool mode() const { return m_privacyMode; }
    bool dataRetentionEnabled() const { return m_dataRetentionEnabled; }
    bool zdrActive() const { return m_zdrActive; }
    bool enforcedByOrg() const { return m_enforcedByOrg; }
    bool orgTrainingOptOut() const { return m_orgTrainingOptOut; }
    bool orgEnforceZdr() const { return m_orgEnforceZdr; }
    bool orgRoleKnown() const { return m_orgRoleKnown; }
    bool orgCanEdit() const { return m_orgCanEdit; }
    bool orgPolicyKnown() const { return m_orgPolicyKnown; }
    QString orgName() const { return m_orgName; }
    QString pendingDeletionId() const { return m_pendingDeletionId; }
    QString pendingDeletionPurgeAt() const { return m_pendingDeletionPurgeAt; }
    QString latestCompletedDeletionAt() const { return m_latestCompletedDeletionAt; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setDataRetention(bool enabled);
    Q_INVOKABLE void scheduleDeletion();
    Q_INVOKABLE void cancelDeletion();
    Q_INVOKABLE void setOrgTrainingOptOut(bool enabled);
    Q_INVOKABLE void setOrgEnforceZdr(bool enabled);

signals:
    void changed();

private:
    void applyEvent(const QJsonObject &payload);
    bool prepareMutation();
    void mutation(const QString &command, const QJsonObject &params = {});

    bool m_loaded = false;
    bool m_loading = false;
    QString m_error;
    QString m_localWarning;
    bool m_privacyMode = false;
    bool m_dataRetentionEnabled = true;
    bool m_zdrActive = false;
    bool m_enforcedByOrg = false;
    bool m_orgTrainingOptOut = false;
    bool m_orgEnforceZdr = false;
    bool m_orgRoleKnown = false;
    bool m_orgCanEdit = false;
    bool m_orgPolicyKnown = false;
    QString m_orgName;
    QString m_pendingDeletionId;
    QString m_pendingDeletionPurgeAt;
    QString m_latestCompletedDeletionAt;
};

} // namespace kivi::ui
