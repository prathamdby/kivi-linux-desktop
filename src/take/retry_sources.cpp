#include "take/retry_sources.h"

#include "store/retainedaudio.h"

#include <QSet>

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

constexpr int kMostTakes = 500;

bool isUnfinished(const QString &status) {
    static const QSet<QString> unfinished{u"failed"_s, u"rawOnly"_s, u"suspect"_s, u"audioPending"_s};
    return unfinished.contains(status);
}

// Takes saved before Kivi knew workspaces name none, and belong to any.
bool inWorkspace(const AccountScope &scope, const QString &orgId, const QString &workspaceId) {
    return (orgId.isEmpty() && workspaceId.isEmpty())
           || (orgId == scope.orgId && workspaceId == scope.workspaceId);
}

bool belongsTo(const AccountScope &scope, const QJsonObject &meta) {
    return meta.value("ownerId"_L1).toString() == scope.userId
           && inWorkspace(scope, meta.value("orgId"_L1).toString(), meta.value("workspaceId"_L1).toString());
}

TakeRecord recordFrom(const QString &takeId, const QJsonObject &meta) {
    TakeRecord record;
    record.id = takeId;
    record.createdAt = QDateTime::fromString(meta.value("createdAt"_L1).toString(), Qt::ISODateWithMs);
    record.mode = meta.value("mode"_L1).toString(record.mode);
    record.rawText = meta.value("rawText"_L1).toString();
    record.appName = meta.value("appName"_L1).toString();
    record.appClass = meta.value("appClass"_L1).toString();
    record.languageHint = meta.value("languageHint"_L1).toString();
    record.stylePreset = meta.value("stylePreset"_L1).toString();
    record.durationMs = static_cast<qint64>(meta.value("durationMs"_L1).toDouble());
    record.orgId = meta.value("orgId"_L1).toString();
    record.workspaceId = meta.value("workspaceId"_L1).toString();
    return record;
}

} // namespace

QJsonObject recordingMeta(const TakeRecord &record, const QString &label) {
    QJsonObject meta{
        {"mode"_L1, record.mode},
        {"status"_L1, record.status},
        {"label"_L1, label},
        {"resolved"_L1, false},
        {"error"_L1, record.error},
        {"appName"_L1, record.appName},
        {"appClass"_L1, record.appClass},
        {"languageHint"_L1, record.languageHint},
        {"stylePreset"_L1, record.stylePreset},
        {"orgId"_L1, record.orgId},
        {"workspaceId"_L1, record.workspaceId},
        {"createdAt"_L1, record.createdAt.toString(Qt::ISODateWithMs)},
    };
    if (!record.rawText.isEmpty())
        meta.insert("rawText"_L1, record.rawText);
    return meta;
}

RetrySources::RetrySources(const HistoryStore &history, Kivi::RetainedAudioStore &recordings,
                           const AccountPort &account)
    : m_history(history), m_recordings(recordings), m_account(account) {}

QStringList RetrySources::all() const {
    const std::optional<AccountScope> scope = m_account.scope();
    if (!scope)
        return {};
    QStringList recorded;
    for (const QVariant &value : m_recordings.list(scope->userId)) {
        const QJsonObject meta = QJsonObject::fromVariantMap(value.toMap());
        if (belongsTo(*scope, meta))
            recorded.append(meta.value("takeId"_L1).toString());
    }
    QStringList takes;
    for (const QVariant &value : m_history.list(kMostTakes)) {
        const QVariantMap row = value.toMap();
        const QString id = row.value(u"id"_s).toString();
        if (!isUnfinished(row.value(u"status"_s).toString()))
            continue;
        const std::optional<TakeRecord> record = m_history.find(id);
        if (record && inWorkspace(*scope, record->orgId, record->workspaceId)
            && (!record->rawText.trimmed().isEmpty() || m_recordings.contains(id)))
            takes.append(id);
    }
    for (const QString &id : std::as_const(recorded))
        if (!takes.contains(id))
            takes.append(id);
    return takes;
}

std::optional<RetrySource> RetrySources::load(const QString &takeId, Message *whyNot) const {
    const std::optional<AccountScope> scope = m_account.scope();
    if (!scope) {
        *whyNot = {QT_TRANSLATE_NOOP("Kivi", "Sign in to retry a failed dictation.")};
        return std::nullopt;
    }
    std::optional<TakeRecord> record = m_history.find(takeId);
    if (record && !inWorkspace(*scope, record->orgId, record->workspaceId))
        record.reset();
    RetrySource source;
    if (m_recordings.contains(takeId)) {
        QJsonObject meta;
        if (!m_recordings.load(takeId, &source.pcm, &meta) || source.pcm.isEmpty()) {
            *whyNot = {QT_TRANSLATE_NOOP("Kivi", "This recording could not be loaded for retry.")};
            return std::nullopt;
        }
        // A recording that has lost its details, or was made signed out, names no
        // owner; its history row does.
        const bool unowned = meta.value("ownerId"_L1).toString().isEmpty();
        if (unowned ? !record : !belongsTo(*scope, meta)) {
            *whyNot = {QT_TRANSLATE_NOOP("Kivi", "This failed dictation is no longer available to retry.")};
            return std::nullopt;
        }
        source.original = unowned ? *record : recordFrom(takeId, meta);
    } else {
        if (!record) {
            *whyNot = {QT_TRANSLATE_NOOP("Kivi", "This failed dictation is no longer available to retry.")};
            return std::nullopt;
        }
        if (record->rawText.trimmed().isEmpty()) {
            *whyNot = {QT_TRANSLATE_NOOP("Kivi", "There is no recording or text to retry for this take.")};
            return std::nullopt;
        }
        source.original = *record;
    }
    source.original.ownerId = scope->userId;
    source.original.orgId = scope->orgId;
    source.original.workspaceId = scope->workspaceId;
    return source;
}

} // namespace kivi::take
