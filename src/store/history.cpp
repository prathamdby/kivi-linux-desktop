#include "store/history.h"

#include "core/paths.h"

#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariantMap>

namespace {

const QString kSelectColumns = QStringLiteral(
    "id, created_at, mode, status, raw_text, formatted_text, app_name, app_class, "
    "language_hint, style_preset, duration_ms, error");

QVariantMap rowFromQuery(const QSqlQuery &query) {
    QVariantMap row;
    row.insert(QStringLiteral("id"), query.value(0).toString());
    row.insert(QStringLiteral("created_at"), query.value(1).toString());
    row.insert(QStringLiteral("mode"), query.value(2).toString());
    row.insert(QStringLiteral("status"), query.value(3).toString());
    row.insert(QStringLiteral("raw_text"), query.value(4).toString());
    row.insert(QStringLiteral("formatted_text"), query.value(5).toString());
    row.insert(QStringLiteral("app_name"), query.value(6).toString());
    row.insert(QStringLiteral("app_class"), query.value(7).toString());
    row.insert(QStringLiteral("language_hint"), query.value(8).toString());
    row.insert(QStringLiteral("style_preset"), query.value(9).toString());
    row.insert(QStringLiteral("duration_ms"), query.value(10).toLongLong());
    row.insert(QStringLiteral("error"), query.value(11).toString());
    return row;
}

} // namespace

HistoryStore::HistoryStore(const QString &path) {
    KiviPaths::ensureDir(QFileInfo(path).absolutePath());
    m_connectionName = QStringLiteral("kivi_history_%1").arg(reinterpret_cast<quintptr>(this), 0, 16);
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(path);
    if (!m_db.open())
        return;
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("PRAGMA secure_delete = ON"));
    m_valid = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS takes ("
        "id TEXT PRIMARY KEY, created_at TEXT NOT NULL, mode TEXT NOT NULL, status TEXT NOT NULL, "
        "raw_text TEXT NOT NULL DEFAULT '', formatted_text TEXT NOT NULL DEFAULT '', "
        "app_name TEXT NOT NULL DEFAULT '', app_class TEXT NOT NULL DEFAULT '', "
        "language_hint TEXT NOT NULL DEFAULT '', style_preset TEXT NOT NULL DEFAULT '', "
        "duration_ms INTEGER NOT NULL DEFAULT 0, error TEXT NOT NULL DEFAULT '', "
        "owner_id TEXT NOT NULL DEFAULT '', org_id TEXT NOT NULL DEFAULT '', "
        "workspace_id TEXT NOT NULL DEFAULT '')"));
    if (!m_valid)
        return;
    ensureColumn(QStringLiteral("owner_id"), QStringLiteral("TEXT NOT NULL DEFAULT ''"));
    ensureColumn(QStringLiteral("org_id"), QStringLiteral("TEXT NOT NULL DEFAULT ''"));
    ensureColumn(QStringLiteral("workspace_id"), QStringLiteral("TEXT NOT NULL DEFAULT ''"));
    query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS takes_owner_created "
                              "ON takes(owner_id, created_at DESC)"));
}

HistoryStore::~HistoryStore() {
    if (m_db.isValid()) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

void HistoryStore::ensureColumn(const QString &name, const QString &definition) {
    QSqlQuery info(m_db);
    if (!info.exec(QStringLiteral("PRAGMA table_info(takes)")))
        return;
    while (info.next()) {
        if (info.value(1).toString() == name)
            return;
    }
    QSqlQuery alter(m_db);
    alter.exec(QStringLiteral("ALTER TABLE takes ADD COLUMN %1 %2").arg(name, definition));
}

void HistoryStore::setOwner(const QString &userId, const QString &orgId,
                            const QString &workspaceId) {
    m_owner = userId.isNull() ? QStringLiteral("") : userId;
    m_orgId = orgId.isNull() ? QStringLiteral("") : orgId;
    m_workspaceId = workspaceId.isNull() ? QStringLiteral("") : workspaceId;
}

bool HistoryStore::add(const TakeRecord &record) {
    if (!m_valid)
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO takes (id, created_at, mode, status, raw_text, formatted_text, app_name, "
        "app_class, language_hint, style_preset, duration_ms, error, owner_id, org_id, workspace_id) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    const QDateTime created = record.createdAt.isValid() ? record.createdAt.toUTC() : QDateTime::currentDateTimeUtc();
    query.addBindValue(record.id);
    query.addBindValue(created.toString(Qt::ISODateWithMs));
    query.addBindValue(record.mode);
    query.addBindValue(record.status);
    query.addBindValue(record.rawText);
    query.addBindValue(record.formattedText);
    query.addBindValue(record.appName);
    query.addBindValue(record.appClass);
    query.addBindValue(record.languageHint);
    query.addBindValue(record.stylePreset);
    query.addBindValue(record.durationMs);
    query.addBindValue(record.error);
    const bool unowned = record.ownerId.isEmpty();
    const QString owner = unowned ? m_owner : record.ownerId;
    const QString org = unowned && record.orgId.isEmpty() ? m_orgId : record.orgId;
    const QString workspace = unowned && record.workspaceId.isEmpty() ? m_workspaceId : record.workspaceId;
    query.addBindValue(owner.isNull() ? QStringLiteral("") : owner);
    query.addBindValue(org.isNull() ? QStringLiteral("") : org);
    query.addBindValue(workspace.isNull() ? QStringLiteral("") : workspace);
    return query.exec();
}

QVariantList HistoryStore::list(int limit, const QString &queryText) const {
    QVariantList rows;
    if (!m_valid)
        return rows;
    QSqlQuery query(m_db);
    const QString trimmed = queryText.trimmed();
    if (trimmed.isEmpty()) {
        query.prepare(QStringLiteral(
            "SELECT %1 FROM takes WHERE owner_id = ? "
            "ORDER BY created_at DESC, rowid DESC LIMIT ?").arg(kSelectColumns));
    query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
    query.addBindValue(qBound(1, limit, 500));
    } else {
        const QString like = QStringLiteral("%") + trimmed + QStringLiteral("%");
        query.prepare(QStringLiteral(
            "SELECT %1 FROM takes WHERE owner_id = ? AND (formatted_text LIKE ? OR raw_text LIKE ?) "
            "ORDER BY created_at DESC, rowid DESC LIMIT ?").arg(kSelectColumns));
        query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
        query.addBindValue(like);
        query.addBindValue(like);
        query.addBindValue(qBound(1, limit, 500));
    }
    if (!query.exec())
        return rows;
    while (query.next())
        rows.append(rowFromQuery(query));
    return rows;
}

std::optional<TakeRecord> HistoryStore::find(const QString &id) const {
    if (!m_valid)
        return std::nullopt;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT created_at, mode, status, raw_text, formatted_text, app_name, app_class, language_hint, "
        "style_preset, duration_ms, error, org_id, workspace_id FROM takes WHERE id = ? AND owner_id = ?"));
    query.addBindValue(id);
    query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
    if (!query.exec() || !query.next())
        return std::nullopt;
    TakeRecord record;
    record.id = id;
    record.createdAt = QDateTime::fromString(query.value(0).toString(), Qt::ISODateWithMs);
    record.mode = query.value(1).toString();
    record.status = query.value(2).toString();
    record.rawText = query.value(3).toString();
    record.formattedText = query.value(4).toString();
    record.appName = query.value(5).toString();
    record.appClass = query.value(6).toString();
    record.languageHint = query.value(7).toString();
    record.stylePreset = query.value(8).toString();
    record.durationMs = query.value(9).toLongLong();
    record.error = query.value(10).toString();
    record.ownerId = m_owner;
    record.orgId = query.value(11).toString();
    record.workspaceId = query.value(12).toString();
    return record;
}

QVariantList HistoryStore::listForOwner(const QString &ownerId, int limit) const {
    QVariantList rows;
    if (!m_valid)
        return rows;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT %1 FROM takes WHERE owner_id = ? "
        "ORDER BY created_at DESC, rowid DESC LIMIT ?").arg(kSelectColumns));
    query.addBindValue(ownerId.isNull() ? QStringLiteral("") : ownerId);
    query.addBindValue(qBound(1, limit, 500));
    if (!query.exec())
        return rows;
    while (query.next())
        rows.append(rowFromQuery(query));
    return rows;
}

bool HistoryStore::remove(const QString &id) {
    if (!m_valid)
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM takes WHERE id = ? AND owner_id = ?"));
    query.addBindValue(id);
    query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
    return query.exec();
}

bool HistoryStore::contains(const QString &id) const {
    if (!m_valid)
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT 1 FROM takes WHERE id = ? AND owner_id = ?"));
    query.addBindValue(id);
    query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
    return query.exec() && query.next();
}

bool HistoryStore::clear() {
    if (!m_valid)
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM takes WHERE owner_id = ?"));
    query.addBindValue(m_owner.isNull() ? QStringLiteral("") : m_owner);
    if (!query.exec())
        return false;
    return query.exec(QStringLiteral("VACUUM"));
}

bool HistoryStore::clearAll() {
    if (!m_valid)
        return false;
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("DELETE FROM takes")))
        return false;
    return query.exec(QStringLiteral("VACUUM"));
}

int HistoryStore::count() const {
    return countForOwner(m_owner);
}

int HistoryStore::countForOwner(const QString &ownerId) const {
    if (!m_valid)
        return 0;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM takes WHERE owner_id = ?"));
    query.addBindValue(ownerId.isNull() ? QStringLiteral("") : ownerId);
    return query.exec() && query.next() ? query.value(0).toInt() : 0;
}

int HistoryStore::claimUnclaimed(const QString &ownerId, const QString &orgId,
                                 const QString &workspaceId) {
    if (!m_valid || ownerId.isEmpty())
        return 0;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE takes SET owner_id = ?, org_id = ?, workspace_id = ? WHERE owner_id = ''"));
    query.addBindValue(ownerId);
    query.addBindValue(orgId);
    query.addBindValue(workspaceId);
    return query.exec() ? query.numRowsAffected() : 0;
}

bool HistoryStore::purgeOwnerBefore(const QString &ownerId, const QDateTime &beforeUtc,
                                    const QString &orgId, const QString &workspaceId,
                                    bool accountWide) {
    if (!m_valid || ownerId.isEmpty() || !beforeUtc.isValid())
        return false;
    QSqlQuery query(m_db);
    if (accountWide) {
        query.prepare(QStringLiteral(
            "DELETE FROM takes WHERE owner_id = ? AND created_at < ?"));
        query.addBindValue(ownerId);
        query.addBindValue(beforeUtc.toUTC().toString(Qt::ISODateWithMs));
    } else {
        query.prepare(QStringLiteral(
            "DELETE FROM takes WHERE owner_id = ? AND created_at < ? "
            "AND org_id = ? AND workspace_id = ?"));
        query.addBindValue(ownerId);
        query.addBindValue(beforeUtc.toUTC().toString(Qt::ISODateWithMs));
        query.addBindValue(orgId);
        query.addBindValue(workspaceId);
    }
    if (!query.exec())
        return false;
    QSqlQuery vacuum(m_db);
    vacuum.exec(QStringLiteral("VACUUM"));
    return true;
}
