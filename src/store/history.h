#pragma once

#include <QDateTime>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

struct TakeRecord {
    QString id;
    QDateTime createdAt;
    QString mode = QStringLiteral("dictate");
    QString status = QStringLiteral("complete"); // complete, failed, cancelled, rawOnly, retried
    QString rawText;
    QString formattedText;
    QString appName;
    QString appClass;
    QString languageHint;
    QString stylePreset;
    qint64 durationMs = 0;
    QString error;
    // Account scope. Rows with an empty owner are legacy/unclaimed and are
    // claimed once by the first verified sign-in.
    QString ownerId;
    QString orgId;
    QString workspaceId;
};

class HistoryStore {
public:
    explicit HistoryStore(const QString &path);
    ~HistoryStore();

    HistoryStore(const HistoryStore &) = delete;
    HistoryStore &operator=(const HistoryStore &) = delete;

    bool isValid() const { return m_valid; }
    // A record with an owner keeps its org and workspace as given; one without
    // takes the active scope.
    bool add(const TakeRecord &record);
    // The active owner's row, with the org and workspace list() leaves out.
    std::optional<TakeRecord> find(const QString &id) const;

    // Active account scope. list()/remove()/clear() only touch rows owned by
    // this account; the default empty owner preserves standalone usage.
    void setOwner(const QString &userId, const QString &orgId = {},
                  const QString &workspaceId = {});
    QString owner() const { return m_owner; }
    QString orgId() const { return m_orgId; }
    QString workspaceId() const { return m_workspaceId; }

    QVariantList list(int limit = 100, const QString &query = {}) const;
    QVariantList listForOwner(const QString &ownerId, int limit = 100) const;
    bool remove(const QString &id);
    bool contains(const QString &id) const;
    // Clears rows for the current owner and compacts the database.
    bool clear();
    bool clearAll();
    int count() const;
    int countForOwner(const QString &ownerId) const;

    // Assigns legacy/unclaimed rows (owner_id = '') to the verified owner.
    int claimUnclaimed(const QString &ownerId, const QString &orgId,
                       const QString &workspaceId);
    // Deletes rows owned by `ownerId` created strictly before `beforeUtc`.
    // Account-wide purges ignore org/workspace; workspace purges require an
    // exact org + workspace match.
    bool purgeOwnerBefore(const QString &ownerId, const QDateTime &beforeUtc,
                          const QString &orgId, const QString &workspaceId,
                          bool accountWide);

private:
    void ensureColumn(const QString &name, const QString &definition);

    QString m_connectionName;
    QSqlDatabase m_db;
    bool m_valid = false;
    QString m_owner = QStringLiteral("");
    QString m_orgId = QStringLiteral("");
    QString m_workspaceId = QStringLiteral("");
};
