#pragma once

#include "ui/models/accountpage.h"

#include <QJsonObject>
#include <QVariantMap>

namespace kivi::ui {

class PrivacyModel : public AccountPage {
    Q_OBJECT
    // Each row of the pane: see privacyrows.h.
    Q_PROPERTY(QVariantMap rows READ rows NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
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

    QVariantMap rows() const;
    bool loaded() const { return m_loaded; }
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
    // Something to tell the person for a few seconds.
    void toast(const QString &text);

private:
    void clearAccountData() override;
    bool beginSave();
    void applyEvent(const QJsonObject &payload);
    void mutation(const QString &command, const QJsonObject &params = {});

    QJsonObject m_state;
    bool m_loaded = false;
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
