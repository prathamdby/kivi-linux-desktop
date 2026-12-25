#include "store/deletion.h"

#include "core/timings.h"
#include "core/paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariantMap>

namespace {

QString isoOrEmpty(const QDateTime &value) {
    return value.isValid() ? value.toUTC().toString(Qt::ISODateWithMs) : QString();
}

QDateTime parseIso(const QString &value) {
    QDateTime out;
    if (DeletionLedger::parseUtcStrict(value, &out))
        return out;
    return QDateTime();
}

} // namespace

DeletionPurge DeletionState::purgeOwed() const {
    DeletionPurge purge;
    purge.owner = owner;
    purge.id = purgeOwedId;
    purge.beforeUtc = purgeOwedBefore;
    purge.orgId = purgeOwedOrgId;
    purge.workspaceId = purgeOwedWorkspaceId;
    purge.accountWide = purgeOwedOrgId.isEmpty() || purgeOwedWorkspaceId.isEmpty();
    return purge;
}

DeletionLedger::DeletionLedger(const QString &databasePath, const QString &wipeOwedPath)
    : m_wipeOwedPath(wipeOwedPath) {
    if (m_wipeOwedPath.isEmpty())
        m_wipeOwedPath = QFileInfo(databasePath).absolutePath() + QStringLiteral("/wipe-owed.json");
    KiviPaths::ensureDir(QFileInfo(databasePath).absolutePath());
    m_connectionName = QStringLiteral("kivi_deletion_%1").arg(reinterpret_cast<quintptr>(this), 0, 16);
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(databasePath);
    if (!m_db.open())
        return;
    QSqlQuery pragma(m_db);
    pragma.exec(QStringLiteral("PRAGMA secure_delete = ON"));
    pragma.exec(QStringLiteral("PRAGMA busy_timeout = %1").arg(Kivi::kTimings.store.databaseBusy));
    m_valid = true;
    ensureSchema();
}

DeletionLedger::~DeletionLedger() {
    if (m_db.isValid()) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

void DeletionLedger::ensureSchema() {
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS content_deletion_states ("
            "owner TEXT PRIMARY KEY, pending_id TEXT NOT NULL DEFAULT '', "
            "pending_purge_at TEXT NOT NULL DEFAULT '', pending_org TEXT NOT NULL DEFAULT '', "
            "pending_workspace TEXT NOT NULL DEFAULT '', reconciliation_required INTEGER NOT NULL DEFAULT 0, "
            "last_applied_id TEXT NOT NULL DEFAULT '', last_applied_at TEXT NOT NULL DEFAULT '', "
            "purge_owed_id TEXT NOT NULL DEFAULT '', purge_owed_before TEXT NOT NULL DEFAULT '', "
            "purge_owed_org TEXT NOT NULL DEFAULT '', purge_owed_workspace TEXT NOT NULL DEFAULT '', "
            "applied_coverage TEXT NOT NULL DEFAULT '[]')"))) {
        m_lastError = query.lastError().text();
        m_valid = false;
    }
}

bool DeletionLedger::parseUtcStrict(const QString &text, QDateTime *out) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    static const QRegularExpression offsetZone(QStringLiteral("(Z|[+-]\\d{2}:\\d{2})$"));
    if (!offsetZone.match(trimmed).hasMatch())
        return false;
    QDateTime parsed = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(trimmed, Qt::ISODate);
    if (!parsed.isValid())
        return false;
    const Qt::TimeSpec spec = parsed.timeSpec();
    if (spec != Qt::UTC && spec != Qt::OffsetFromUTC)
        return false;
    if (out)
        *out = parsed.toUTC();
    return true;
}

bool DeletionLedger::isGuid(const QString &text) {
    static const QRegularExpression guid(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    return guid.match(text).hasMatch();
}

DeletionState DeletionLedger::read(const QString &owner) const {
    DeletionState state;
    state.owner = owner;
    if (!m_valid || owner.isEmpty())
        return state;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT pending_id, pending_purge_at, pending_org, pending_workspace, "
        "reconciliation_required, last_applied_id, last_applied_at, purge_owed_id, "
        "purge_owed_before, purge_owed_org, purge_owed_workspace "
        "FROM content_deletion_states WHERE owner = ?"));
    query.addBindValue(owner);
    if (!query.exec() || !query.next())
        return state;
    state.pendingId = query.value(0).toString();
    state.pendingPurgeAt = parseIso(query.value(1).toString());
    state.pendingOrgId = query.value(2).toString();
    state.pendingWorkspaceId = query.value(3).toString();
    state.reconciliationRequired = query.value(4).toInt() != 0;
    state.lastAppliedId = query.value(5).toString();
    state.lastAppliedAt = parseIso(query.value(6).toString());
    state.purgeOwedId = query.value(7).toString();
    state.purgeOwedBefore = parseIso(query.value(8).toString());
    state.purgeOwedOrgId = query.value(9).toString();
    state.purgeOwedWorkspaceId = query.value(10).toString();
    return state;
}

QList<DeletionState> DeletionLedger::readAll() const {
    QList<DeletionState> states;
    if (!m_valid)
        return states;
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT owner FROM content_deletion_states ORDER BY owner")))
        return states;
    QStringList owners;
    while (query.next())
        owners.append(query.value(0).toString());
    for (const QString &owner : owners) {
        DeletionState state = read(owner);
        if (!state.owner.isEmpty())
            states.append(state);
    }
    return states;
}

bool DeletionLedger::writeState(const DeletionState &state) {
    if (!m_valid || state.owner.isEmpty())
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO content_deletion_states "
        "(owner, pending_id, pending_purge_at, pending_org, pending_workspace, reconciliation_required, "
        "last_applied_id, last_applied_at, purge_owed_id, purge_owed_before, purge_owed_org, "
        "purge_owed_workspace, applied_coverage) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, COALESCE("
        "(SELECT applied_coverage FROM content_deletion_states WHERE owner = ?), '[]'))"));
    query.addBindValue(state.owner);
    query.addBindValue(state.pendingId);
    query.addBindValue(isoOrEmpty(state.pendingPurgeAt));
    query.addBindValue(state.pendingOrgId);
    query.addBindValue(state.pendingWorkspaceId);
    query.addBindValue(state.reconciliationRequired ? 1 : 0);
    query.addBindValue(state.lastAppliedId);
    query.addBindValue(isoOrEmpty(state.lastAppliedAt));
    query.addBindValue(state.purgeOwedId);
    query.addBindValue(isoOrEmpty(state.purgeOwedBefore));
    query.addBindValue(state.purgeOwedOrgId);
    query.addBindValue(state.purgeOwedWorkspaceId);
    query.addBindValue(state.owner);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool DeletionLedger::recordPreflight(const QString &owner) {
    if (!m_valid || owner.isEmpty())
        return false;
    DeletionState state = read(owner);
    state.owner = owner;
    state.reconciliationRequired = true;
    return writeState(state);
}

bool DeletionLedger::recordScheduled(const QString &owner, const QString &id,
                                     const QDateTime &purgeAt, const QString &orgId,
                                     const QString &workspaceId) {
    if (!m_valid || owner.isEmpty() || id.isEmpty() || !purgeAt.isValid())
        return false;
    DeletionState state = read(owner);
    state.owner = owner;
    state.pendingId = id;
    state.pendingPurgeAt = purgeAt.toUTC();
    state.pendingOrgId = orgId;
    state.pendingWorkspaceId = workspaceId;
    state.reconciliationRequired = false;
    return writeState(state);
}

bool DeletionLedger::recordCancelled(const QString &owner) {
    if (!m_valid || owner.isEmpty())
        return false;
    DeletionState state = read(owner);
    state.owner = owner;
    state.pendingId.clear();
    state.pendingPurgeAt = QDateTime();
    state.pendingOrgId.clear();
    state.pendingWorkspaceId.clear();
    state.reconciliationRequired = false;
    return writeState(state);
}

bool DeletionLedger::applyCompleted(const QString &owner, const QString &id,
                                    const QDateTime &completedAt, const QString &orgId,
                                    const QString &workspaceId, DeletionPurge *accepted) {
    if (accepted)
        *accepted = DeletionPurge();
    if (!m_valid || owner.isEmpty() || id.isEmpty() || !completedAt.isValid())
        return false;
    if ((!orgId.isEmpty() && !DeletionLedger::isGuid(orgId))
        || (!workspaceId.isEmpty() && !DeletionLedger::isGuid(workspaceId)))
        return false;
    const bool accountWide = orgId.isEmpty() || workspaceId.isEmpty();
    DeletionState state = read(owner);
    state.owner = owner;
    if (state.lastAppliedId == id)
        return true;
    DeletionPurge next;
    next.owner = owner;
    next.id = id;
    next.beforeUtc = completedAt.toUTC();
    next.orgId = orgId;
    next.workspaceId = workspaceId;
    next.accountWide = accountWide;
    if (state.hasPurgeOwed()) {
        const DeletionPurge existing = state.purgeOwed();
        const bool covers = next.beforeUtc >= existing.beforeUtc
                            && (next.accountWide
                                || (!existing.accountWide
                                    && next.orgId.compare(existing.orgId, Qt::CaseInsensitive) == 0
                                    && next.workspaceId.compare(existing.workspaceId, Qt::CaseInsensitive) == 0));
        if (!covers)
            return true;
    }
    state.lastAppliedId = id;
    state.lastAppliedAt = completedAt.toUTC();
    state.purgeOwedId = id;
    state.purgeOwedBefore = completedAt.toUTC();
    state.purgeOwedOrgId = orgId;
    state.purgeOwedWorkspaceId = workspaceId;
    state.reconciliationRequired = false;
    if (!writeState(state))
        return false;
    if (accepted)
        *accepted = next;
    return true;
}

bool DeletionLedger::finishPurge(const QString &owner, const QString &purgeId) {
    if (!m_valid || owner.isEmpty() || purgeId.isEmpty())
        return false;
    DeletionState state = read(owner);
    if (state.purgeOwedId != purgeId)
        return true;
    state.purgeOwedId.clear();
    state.purgeOwedBefore = QDateTime();
    state.purgeOwedOrgId.clear();
    state.purgeOwedWorkspaceId.clear();
    return writeState(state);
}

QList<DeletionPurge> DeletionLedger::owedPurges() const {
    QList<DeletionPurge> purges;
    for (const DeletionState &state : readAll()) {
        if (state.hasPurgeOwed()) {
            DeletionPurge purge = state.purgeOwed();
            if (purge.beforeUtc.isValid())
                purges.append(purge);
        }
    }
    return purges;
}

bool DeletionLedger::saveWipeOwed(const QString &owner, const QString &purgeId, bool remove) {
    KiviPaths::ensureDir(QFileInfo(m_wipeOwedPath).absolutePath());
    QJsonObject root;
    QFile input(m_wipeOwedPath);
    if (input.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
        if (document.isObject())
            root = document.object();
        input.close();
    }
    if (remove) {
        root.remove(owner);
        if (root.isEmpty()) {
            if (QFile::exists(m_wipeOwedPath) && !QFile::remove(m_wipeOwedPath)) {
                m_lastError = QStringLiteral("could not remove wipe-owed marker");
                return false;
            }
            return true;
        }
    } else {
        root.insert(owner, purgeId);
    }
    QSaveFile output(m_wipeOwedPath);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) {
        m_lastError = QStringLiteral("could not write wipe-owed marker");
        return false;
    }
    output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (output.write(payload) != payload.size() || !output.commit()) {
        m_lastError = QStringLiteral("could not write wipe-owed marker");
        return false;
    }
    return true;
}

bool DeletionLedger::markWipeOwed(const QString &owner, const QString &purgeId) {
    if (owner.isEmpty() || purgeId.isEmpty())
        return false;
    return saveWipeOwed(owner, purgeId, false);
}

bool DeletionLedger::clearWipeOwed(const QString &owner, const QString &purgeId) {
    if (owner.isEmpty() || purgeId.isEmpty())
        return false;
    QFile input(m_wipeOwedPath);
    if (!input.open(QIODevice::ReadOnly))
        return true;
    const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
    input.close();
    if (!document.isObject())
        return false;
    const QString current = document.object().value(owner).toString();
    if (current != purgeId)
        return false;
    return saveWipeOwed(owner, purgeId, true);
}

QStringList DeletionLedger::wipeOwedOwners() const {
    QStringList owners;
    QFile input(m_wipeOwedPath);
    if (!input.open(QIODevice::ReadOnly))
        return owners;
    const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
    if (document.isObject())
        owners = document.object().keys();
    return owners;
}
