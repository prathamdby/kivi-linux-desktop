#include "store/clipboard.h"

#include "store/securestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <QVariantMap>

namespace Kivi {

namespace {

constexpr int kFormatVersion = 1;

const QString kLoadError = QStringLiteral("saved clipboard could not be loaded. new clips will still work.");
const QString kSaveError = QStringLiteral("clipboard is available this session, but could not be saved. free disk space and try again.");
const QString kDeleteError = QStringLiteral("clipboard history could not be removed from disk. try again.");

QString isoString(const QDateTime &value) {
    return value.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime parseIso(const QString &value) {
    QDateTime parsed = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(value, Qt::ISODate);
    return parsed.isValid() ? parsed.toUTC() : QDateTime();
}

} // namespace

ClipboardHistory::ClipboardHistory(const QString &storagePath, QObject *parent)
    : QObject(parent), m_path(storagePath) {
    load();
}

QString ClipboardHistory::owner() const {
    return m_owner;
}

bool ClipboardHistory::enabled() const {
    return m_enabled;
}

bool ClipboardHistory::incognito() const {
    return m_incognito;
}

int ClipboardHistory::count() const {
    return static_cast<int>(m_entries.size());
}

QString ClipboardHistory::persistenceError() const {
    return m_persistenceError;
}

QString ClipboardHistory::normalize(const QString &text) {
    QString normalized = text.normalized(QString::NormalizationForm_C);
    int end = normalized.size();
    while (end > 0 && normalized.at(end - 1).isSpace())
        --end;
    normalized.truncate(end);
    return normalized;
}

QStringList ClipboardHistory::validSources() {
    return {QStringLiteral("kivi"), QStringLiteral("general")};
}

bool ClipboardHistory::open(const QByteArray &sealed, QByteArray *plain) {
    if (!m_key.isEmpty() && Kivi::SecureStore::decrypt(sealed, m_key, plain))
        return true;
    const QList<QByteArray> keys = Kivi::SecureStore::storedKeys(QStringLiteral("clipboard"));
    for (const QByteArray &key : keys) {
        if (Kivi::SecureStore::decrypt(sealed, key, plain)) {
            m_key = key;
            return true;
        }
    }
    return false;
}

void ClipboardHistory::setOwner(const QString &userId) {
    if (m_ownerAssigned && m_owner == userId)
        return;
    m_ownerAssigned = true;
    m_owner = userId;
    m_entries.clear();
    m_persistenceError.clear();
    if (m_enabled)
        load();
    emit changed();
}

void ClipboardHistory::setEnabled(bool enabled) {
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    m_entries.clear();
    m_persistenceError.clear();
    if (enabled)
        load();
    emit changed();
}

void ClipboardHistory::setIncognito(bool incognito) {
    m_incognito = incognito;
}

void ClipboardHistory::recordText(const QString &text, const QString &source) {
    if (!m_enabled || m_incognito)
        return;
    if (!validSources().contains(source))
        return;

    QString normalized = normalize(text);
    if (normalized.isEmpty())
        return;

    if (source == QStringLiteral("general")) {
        if (normalized.size() > MaxTextLength)
            return;
    } else if (normalized.size() > MaxTextLength) {
        normalized = normalize(normalized.left(MaxTextLength));
        if (normalized.isEmpty())
            return;
    }

    if (!m_entries.isEmpty()) {
        const Entry &newest = m_entries.first();
        if (newest.source == source && newest.text == normalized)
            return;
    }

    Entry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.text = normalized;
    entry.source = source;
    entry.createdAt = QDateTime::currentDateTimeUtc();

    m_entries.prepend(entry);
    while (m_entries.size() > Capacity)
        m_entries.removeLast();

    save();
    emit changed();
}

void ClipboardHistory::removeText(const QString &text) {
    const QString target = normalize(text);
    bool removed = false;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (normalize(m_entries.at(i).text) == target) {
            m_entries.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        return;
    save();
    emit changed();
}

void ClipboardHistory::purgeBefore(const QDateTime &beforeUtc) {
    if (!beforeUtc.isValid())
        return;
    bool removed = false;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (m_entries.at(i).createdAt < beforeUtc.toUTC()) {
            m_entries.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        return;
    save();
    emit changed();
}

bool ClipboardHistory::purgeOwnerBefore(const QString &owner, const QDateTime &beforeUtc) {
    if (!beforeUtc.isValid())
        return false;
    if (m_path.isEmpty())
        return true;
    // What has not reached the file yet is put there first, or reading the file
    // again below would lose it.
    if (m_unread && m_ownerAssigned && m_owner == owner && !save()) {
        m_entries.removeIf([&](const Entry &entry) { return entry.createdAt < beforeUtc.toUTC(); });
        emit changed();
        return false;
    }
    QFile file(m_path);
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray raw = file.readAll();
    file.close();
    if (Kivi::SecureStore::isEncrypted(raw)) {
        QByteArray plain;
        if (!open(raw, &plain))
            return false;
        raw = plain;
    }
    const QJsonDocument document = QJsonDocument::fromJson(raw);
    if (!document.isObject())
        return false;
    QJsonObject root = document.object();
    if (root.value(QStringLiteral("owner")).toString() != owner)
        return true;
    const QJsonArray entries = root.value(QStringLiteral("entries")).toArray();
    QJsonArray kept;
    for (const QJsonValue &value : entries) {
        const QJsonObject object = value.toObject();
        const QDateTime createdAt = parseIso(object.value(QStringLiteral("createdAt")).toString());
        if (createdAt.isValid() && createdAt < beforeUtc.toUTC())
            continue;
        kept.append(object);
    }
    if (kept.size() == entries.size()) {
        if (m_ownerAssigned && m_owner == owner && m_enabled)
            load();
        return true;
    }
    if (kept.isEmpty()) {
        if (!QFile::remove(m_path))
            return false;
    } else {
        root.insert(QStringLiteral("entries"), kept);
        if (m_key.isEmpty())
            m_key = Kivi::SecureStore::writingKey(QStringLiteral("clipboard"));
        if (m_key.isEmpty())
            return false;
        const QByteArray payload =
            Kivi::SecureStore::encrypt(QJsonDocument(root).toJson(QJsonDocument::Compact), m_key);
        QSaveFile output(m_path);
        if (!output.open(QIODevice::WriteOnly))
            return false;
        output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (output.write(payload) != payload.size() || !output.commit())
            return false;
    }
    if (m_ownerAssigned && m_owner == owner) {
        if (m_enabled)
            load();
        else
            m_entries.clear();
        emit changed();
    }
    return true;
}

void ClipboardHistory::clear() {
    m_entries.clear();
    if (!m_path.isEmpty() && QFile::exists(m_path) && !QFile::remove(m_path)) {
        m_persistenceError = kDeleteError;
    } else {
        m_unread = false;
        m_persistenceError.clear();
    }
    emit changed();
}

QVariantList ClipboardHistory::rows(const QString &filter, const QString &query) const {
    QVariantList result;
    if (!m_enabled)
        return result;

    const bool filterKivi = filter == QStringLiteral("kivi");
    const bool filterGeneral = filter == QStringLiteral("general");

    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry &entry = m_entries.at(i);
        QString effectiveSource = entry.source;
        QString effectiveId = entry.id;
        QDateTime effectiveCreatedAt = entry.createdAt;

        if (i + 1 < m_entries.size()) {
            const Entry &older = m_entries.at(i + 1);
            const bool differentSource = entry.source != older.source;
            const bool sameText = normalize(entry.text) == normalize(older.text);
            const qint64 gapMs = qAbs(entry.createdAt.msecsTo(older.createdAt));
            if (differentSource && sameText && gapMs <= qint64(ClubWindowSeconds) * 1000) {
                effectiveSource = QStringLiteral("clubbed");
                ++i;
            }
        }

        if ((filterKivi || filterGeneral) && effectiveSource != filter
            && effectiveSource != QStringLiteral("clubbed")) {
            continue;
        }
        if (!query.isEmpty() && !entry.text.contains(query, Qt::CaseInsensitive))
            continue;

        QVariantMap row;
        row.insert(QStringLiteral("id"), effectiveId);
        row.insert(QStringLiteral("text"), entry.text);
        row.insert(QStringLiteral("source"), effectiveSource);
        row.insert(QStringLiteral("createdAt"), isoString(effectiveCreatedAt));
        result.append(row);
    }
    return result;
}

void ClipboardHistory::load() {
    m_entries.clear();
    m_unread = false;
    if (m_path.isEmpty())
        return;

    QFile file(m_path);
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        m_persistenceError = kLoadError;
        return;
    }
    QByteArray raw = file.readAll();
    file.close();
    const bool encryptedAtRest = Kivi::SecureStore::isEncrypted(raw);
    if (encryptedAtRest) {
        QByteArray plain;
        if (!open(raw, &plain)) {
            m_unread = true;
            m_persistenceError = kLoadError;
            return;
        }
        raw = plain;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        m_persistenceError = kLoadError;
        return;
    }

    const QJsonObject root = document.object();
    const QJsonValue entriesValue = root.value(QStringLiteral("entries"));
    if (!entriesValue.isUndefined() && !entriesValue.isArray()) {
        m_persistenceError = kLoadError;
        return;
    }

    const QString savedOwner = root.value(QStringLiteral("owner")).toString();
    if (savedOwner != m_owner)
        return;

    const QJsonArray entries = entriesValue.toArray();
    for (const QJsonValue &value : entries) {
        if (m_entries.size() >= Capacity)
            break;
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();

        const QString source = object.value(QStringLiteral("source")).toString();
        if (!validSources().contains(source))
            continue;

        QString text = normalize(object.value(QStringLiteral("text")).toString());
        if (text.isEmpty())
            continue;
        if (text.size() > MaxTextLength) {
            if (source != QStringLiteral("kivi"))
                continue;
            text = normalize(text.left(MaxTextLength));
            if (text.isEmpty())
                continue;
        }

        const QDateTime createdAt = parseIso(object.value(QStringLiteral("createdAt")).toString());
        if (!createdAt.isValid())
            continue;

        Entry entry;
        entry.id = object.value(QStringLiteral("id")).toString();
        if (entry.id.isEmpty())
            entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        entry.text = text;
        entry.source = source;
        entry.createdAt = createdAt;
        m_entries.append(entry);
    }
    if (!encryptedAtRest && m_ownerAssigned && !m_entries.isEmpty())
        save();
}

bool ClipboardHistory::save() {
    if (m_path.isEmpty()) {
        m_persistenceError = kSaveError;
        return false;
    }

    // What the file holds is older than what has been copied since.
    if (m_unread) {
        const QList<Entry> newer = m_entries;
        load();
        const bool unread = m_unread;
        m_entries = (newer + m_entries).mid(0, Capacity);
        // Still the load error, which says what is wrong.
        if (unread)
            return false;
    }

    const QString directory = QFileInfo(m_path).absolutePath();
    if (!directory.isEmpty() && !QDir().mkpath(directory)) {
        m_persistenceError = kSaveError;
        return false;
    }

    QJsonArray entries;
    for (const Entry &entry : m_entries) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), entry.id);
        object.insert(QStringLiteral("text"), entry.text);
        object.insert(QStringLiteral("source"), entry.source);
        object.insert(QStringLiteral("createdAt"), isoString(entry.createdAt));
        entries.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("owner"), m_owner);
    root.insert(QStringLiteral("entries"), entries);

    if (m_key.isEmpty())
        m_key = Kivi::SecureStore::writingKey(QStringLiteral("clipboard"));
    if (m_key.isEmpty()) {
        m_persistenceError = kSaveError;
        return false;
    }
    const QByteArray payload = Kivi::SecureStore::encrypt(QJsonDocument(root).toJson(QJsonDocument::Compact), m_key);
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        m_persistenceError = kSaveError;
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        m_persistenceError = kSaveError;
        return false;
    }
    if (!file.commit()) {
        m_persistenceError = kSaveError;
        return false;
    }
    m_persistenceError.clear();
    return true;
}

} // namespace Kivi
