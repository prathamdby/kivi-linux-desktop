#include "ui/models/privacymodel.h"

#include <QJsonObject>

namespace kivi::ui {

PrivacyModel::PrivacyModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("privacy"))
            applyEvent(unwrapEvent(payload));
    });
}

void PrivacyModel::refresh() {
    m_error.clear();
    if (!client()->connected()) {
        m_loaded = false;
        m_loading = false;
        m_error = tr("Kivi is not running.");
        emit changed();
        return;
    }
    if (!signedIn()) {
        applyEvent(QJsonObject{{QStringLiteral("state"), QJsonObject()},
                               {QStringLiteral("loaded"), false},
                               {QStringLiteral("loading"), false},
                               {QStringLiteral("error"), QString()}});
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("privacy_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

void PrivacyModel::setDataRetention(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        prepareMutation();
        return;
    }
    m_dataRetentionEnabled = enabled;
    m_zdrActive = m_orgEnforceZdr || (m_orgTrainingOptOut && !enabled);
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("privacy_set_retention"), {{QStringLiteral("enabled"), enabled}});
}

void PrivacyModel::scheduleDeletion() {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("privacy_schedule_deletion"));
}

void PrivacyModel::cancelDeletion() {
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("privacy_cancel_deletion"));
}

void PrivacyModel::setOrgTrainingOptOut(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        prepareMutation();
        return;
    }
    m_orgTrainingOptOut = enabled;
    m_zdrActive = m_orgEnforceZdr || (enabled && !m_dataRetentionEnabled);
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("privacyMode"), enabled}});
}

void PrivacyModel::setOrgEnforceZdr(bool enabled) {
    if (!client()->connected() || !signedIn()) {
        prepareMutation();
        return;
    }
    m_orgEnforceZdr = enabled;
    if (enabled)
        m_dataRetentionEnabled = false;
    m_zdrActive = enabled || (m_orgTrainingOptOut && !m_dataRetentionEnabled);
    if (!prepareMutation())
        return;
    mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("enforceZdr"), enabled}});
}

bool PrivacyModel::prepareMutation() {
    m_error.clear();
    if (!client()->connected()) {
        m_error = tr("Kivi is not running.");
        emit changed();
        return false;
    }
    if (!signedIn()) {
        m_error = tr("Sign in to manage privacy and data.");
        emit changed();
        return false;
    }
    m_loading = true;
    emit changed();
    return true;
}

void PrivacyModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

void PrivacyModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject state = payload.value(QStringLiteral("state")).toObject();
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
    m_error = errorText(payload);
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
    m_localWarning = payload.value(QStringLiteral("localWarning")).toString();
    emit changed();
}

} // namespace kivi::ui
