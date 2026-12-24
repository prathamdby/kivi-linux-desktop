#pragma once

#include <QDateTime>
#include <QList>
#include <QSqlDatabase>
#include <QString>

// Durable local deletion state. Content deletion receipts arrive from the
// server on every privacy refresh; this ledger makes local purges idempotent,
// records preflight before the server call, and keeps owed purges until every
// local plane has finished removing the covered data.
struct DeletionPurge {
    QString owner;
    QString id;
    QDateTime beforeUtc;
    QString orgId;
    QString workspaceId;
    bool accountWide = false;
};

struct DeletionState {
    QString owner;
    QString pendingId;
    QDateTime pendingPurgeAt;
    QString pendingOrgId;
    QString pendingWorkspaceId;
    bool reconciliationRequired = false;
    QString lastAppliedId;
    QDateTime lastAppliedAt;
    QString purgeOwedId;
    QDateTime purgeOwedBefore;
    QString purgeOwedOrgId;
    QString purgeOwedWorkspaceId;

    bool hasPurgeOwed() const { return !purgeOwedId.isEmpty(); }
    DeletionPurge purgeOwed() const;
};

class DeletionLedger {
public:
    explicit DeletionLedger(const QString &databasePath, const QString &wipeOwedPath = {});
    ~DeletionLedger();

    DeletionLedger(const DeletionLedger &) = delete;
    DeletionLedger &operator=(const DeletionLedger &) = delete;

    bool isValid() const { return m_valid; }
    QString lastError() const { return m_lastError; }

    DeletionState read(const QString &owner) const;
    QList<DeletionState> readAll() const;

    bool recordPreflight(const QString &owner);
    bool recordScheduled(const QString &owner, const QString &id,
                         const QDateTime &purgeAt, const QString &orgId,
                         const QString &workspaceId);
    bool recordCancelled(const QString &owner);

    // Applies a completed deletion receipt. `accepted` is set only when a new
    // local purge is owed; duplicates and receipts covered by an already owed
    // purge return true with no work. Invalid scopes/timestamps return false.
    bool applyCompleted(const QString &owner, const QString &id,
                        const QDateTime &completedAt, const QString &orgId,
                        const QString &workspaceId, DeletionPurge *accepted);
    bool finishPurge(const QString &owner, const QString &purgeId);

    QList<DeletionPurge> owedPurges() const;

    // Durable wipe-owed markers (owner -> purge id) written before a purge
    // starts and removed only after every plane finished.
    bool markWipeOwed(const QString &owner, const QString &purgeId);
    bool clearWipeOwed(const QString &owner, const QString &purgeId);
    QStringList wipeOwedOwners() const;

    static bool parseUtcStrict(const QString &text, QDateTime *out);
    static bool isGuid(const QString &text);

private:
    bool writeState(const DeletionState &state);
    void ensureSchema();
    bool saveWipeOwed(const QString &owner, const QString &purgeId, bool remove);

    QString m_connectionName;
    QSqlDatabase m_db;
    bool m_valid = false;
    mutable QString m_lastError;
    QString m_wipeOwedPath;
};
