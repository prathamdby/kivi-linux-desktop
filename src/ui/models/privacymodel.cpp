#include "ui/models/privacymodel.h"

#include "ui/models/privacyrows.h"

namespace kivi::ui {

PrivacyModel::PrivacyModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, tr("Sign in to manage privacy and data."), true, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("privacy"))
            applyEvent(unwrapEvent(payload));
    });
}

QVariantMap PrivacyModel::rows() const {
    return privacyRowsMap(privacyRows(m_state, signedIn()));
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
        m_loaded = false;
        setLoading(false);
        emit changed();
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("privacy_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

bool PrivacyModel::beginSave() {
    if (beginChange())
        return true;
    emit toast(error());
    return false;
}

void PrivacyModel::setDataRetention(bool enabled) {
    if (!signedIn()) {
        m_state.insert(QStringLiteral("dataRetentionEnabled"), enabled);
        m_dataRetentionEnabled = enabled;
        emit changed();
        return;
    }
    if (beginSave())
        mutation(QStringLiteral("privacy_set_retention"), {{QStringLiteral("enabled"), enabled}});
}

void PrivacyModel::scheduleDeletion() {
    if (beginSave())
        mutation(QStringLiteral("privacy_schedule_deletion"));
}

void PrivacyModel::cancelDeletion() {
    if (beginSave())
        mutation(QStringLiteral("privacy_cancel_deletion"));
}

void PrivacyModel::setOrgTrainingOptOut(bool enabled) {
    if (beginSave())
        mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("privacyMode"), enabled}});
}

void PrivacyModel::setOrgEnforceZdr(bool enabled) {
    if (beginSave())
        mutation(QStringLiteral("privacy_set_org_policy"), {{QStringLiteral("enforceZdr"), enabled}});
}

void PrivacyModel::mutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
        if (!ok)
            emit toast(this->error());
    });
}

void PrivacyModel::clearAccountData() {
    m_state = {};
}

void PrivacyModel::applyEvent(const QJsonObject &payload) {
    const QString warning = payload.value(QStringLiteral("localWarning")).toString();
    const bool warned = !warning.isEmpty() && warning != m_localWarning;
    m_localWarning = warning;
    m_state = payload.value(QStringLiteral("state")).toObject();
    const QJsonObject &state = m_state;
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    setLoading(payload.value(QStringLiteral("loading")).toBool(false));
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
    emit changed();
    if (warned)
        emit toast(warning);
}

} // namespace kivi::ui
