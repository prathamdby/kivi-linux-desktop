#include "ui/models/privacymodel.h"

#include <QCoreApplication>
#include <QJsonObject>

namespace kivi::ui {

PrivacyModel::PrivacyModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, tr("Sign in to manage privacy and data."), true, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("privacy"))
            applyEvent(unwrapEvent(payload));
    });
}

void PrivacyModel::refresh() {
    setError(QString());
    QString offline;
    if (unavailable(offline)) {
        m_loaded = false;
        setLoading(false);
        setError(offline);
        emit changed();
        return;
    }
    if (!signedIn()) {
        applyEvent(QJsonObject{{QStringLiteral("state"), QJsonObject()},
                               {QStringLiteral("loaded"), false},
                               {QStringLiteral("loading"), false},
                               {QStringLiteral("error"), QString()}});
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("privacy_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

void PrivacyModel::setDataRetention(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        beginChange();
        return;
    }
    m_dataRetentionEnabled = enabled;
    m_zdrActive = m_orgEnforceZdr || (m_orgTrainingOptOut && !enabled);
    if (!beginChange())
        return;
    mutation(QStringLiteral("privacy_set_retention"), {{QStringLiteral("enabled"), enabled}});
}

void PrivacyModel::scheduleDeletion() {
    if (!beginChange())
        return;
    mutation(QStringLiteral("privacy_schedule_deletion"));
}

void PrivacyModel::cancelDeletion() {
    if (!beginChange())
        return;
    mutation(QStringLiteral("privacy_cancel_deletion"));
}

void PrivacyModel::setOrgTrainingOptOut(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        beginChange();
        return;
    }
    m_orgTrainingOptOut = enabled;
    m_zdrActive = m_orgEnforceZdr || (enabled && !m_dataRetentionEnabled);
    if (!beginChange())
        return;
    mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("privacyMode"), enabled}});
}

void PrivacyModel::setOrgEnforceZdr(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        beginChange();
        return;
    }
    m_orgEnforceZdr = enabled;
    if (enabled)
        m_dataRetentionEnabled = false;
    m_zdrActive = enabled || (m_orgTrainingOptOut && !m_dataRetentionEnabled);
    if (!beginChange())
        return;
    mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("enforceZdr"), enabled}});
}

void PrivacyModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

void PrivacyModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject state = payload.value(QStringLiteral("state")).toObject();
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    setServiceLoading(payload.value(QStringLiteral("loading")).toBool(false));
    setError(errorText(payload));
    m_privacyMode = state.value(QStringLiteral("privacyMode")).toBool(false);
    m_dataRetentionEnabled = state.value(QStringLiteral("dataRetentionEnabled")).toBool(true);
    m_zdrActive = state.value(QStringLiteral("zdrActive")).toBool(false);
    m_enforcedByOrg = state.value(QStringLiteral("enforcedByOrg")).toBool(false);
    m_orgTrainingOptOut = state.value(QStringLiteral("trainingOptOut")).toBool(false);
    m_orgEnforceZdr = state.value(QStringLiteral("enforceZdr")).toBool(false);
    m_orgRoleKnown = state.value(QStringLiteral("orgRoleKnown")).toBool(false);
    m_orgCanEdit = state.value(QStringLiteral("orgCanEdit")).toBool(false);
    m_orgPolicyKnown = state.value(QStringLiteral("orgPolicyKnown")).toBool(false);
    m_orgName = state.value(QStringLiteral("orgName")).toString();
    const QJsonObject pending = state.value(QStringLiteral("pendingDeletion")).toObject();
    m_pendingDeletionId = pending.value(QStringLiteral("id")).toString();
    m_pendingDeletionPurgeAt = pending.value(QStringLiteral("purgeAt")).toString();
    const QJsonObject completed = state.value(QStringLiteral("latestCompletedDeletion")).toObject();
    m_latestCompletedDeletionAt = completed.value(QStringLiteral("completedAt")).toString();
    const QByteArray warning = payload.value(QStringLiteral("localWarning")).toString().toUtf8();
    m_localWarning = QCoreApplication::translate("Kivi", warning.constData());
    emit changed();
}

} // namespace kivi::ui
