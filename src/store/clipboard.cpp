#include "store/clipboard.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QVariantMap>

namespace Kivi {

namespace {

using kivi::store::SealedFile;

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

ClipboardHistory::ClipboardHistory(const QString &storagePath, const Timings &timings, QObject *parent)
    : QObject(parent), m_path(storagePath), m_file(storagePath, QStringLiteral("clipboard"), timings) {
    connect(&m_file, &SealedFile::keyringOpened, this, &ClipboardHistory::retry);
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

bool ClipboardHistory::catchUp() {
    if (m_file.state() != SealedFile::State::Unreadable)
        return true;
    const QList<Entry> newer = m_entries;
    load();
    m_entries = (newer + m_entries).mid(0, Capacity);
    if (m_file.state() == SealedFile::State::Unreadable)
        return false;
    m_persistenceError.clear();
    return true;
}

void ClipboardHistory::retry() {
    if (!m_enabled || m_persistenceError.isEmpty())
        return;
    // With nothing of its own to write, the file only has to be read.
    if (m_entries.isEmpty())
        catchUp();
    else
        save();
    emit changed();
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
    const bool current = m_ownerAssigned && m_owner == owner;
    const bool purged = purge(owner, current, beforeUtc);
    // Last, since a listener may destroy this.
    if (current)
        emit changed();
    return purged;
}

bool ClipboardHistory::purge(const QString &owner, bool current, const QDateTime &beforeUtc) {
    // What is only in memory has to be in the file, or be deleted, before the
    // file is read again below. With the history off there is nothing there.
    if (current && m_enabled) {
        const bool behind = m_file.state() == SealedFile::State::Unreadable;
        const bool readable = catchUp();
        m_entries.removeIf([&](const Entry &entry) { return entry.createdAt < beforeUtc.toUTC(); });
        if (!readable || (behind && !m_entries.isEmpty() && !save()))
            return false;
    }

    const SealedFile::Content content = m_file.read();
    if (m_file.state() == SealedFile::State::Unreadable)
        return false;
    // Nothing can open it, so deleting it is all there is to delete.
    if (m_file.state() == SealedFile::State::Lost)
        return m_file.remove();
    if (content.bytes.isEmpty())
        return true;
    const QJsonDocument document = QJsonDocument::fromJson(content.bytes);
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
        if (current && m_enabled)
            load();
        return true;
    }
    if (kept.isEmpty()) {
        if (!m_file.remove())
            return false;
    } else {
        root.insert(QStringLiteral("entries"), kept);
        if (!m_file.write(QJsonDocument(root).toJson(QJsonDocument::Compact)))
            return false;
    }
    if (current) {
        if (m_enabled)
            load();
        else
            m_entries.clear();
    }
    return true;
}

void ClipboardHistory::clear() {
    m_entries.clear();
    if (!m_path.isEmpty() && !m_file.remove())
        m_persistenceError = kDeleteError;
    else
        m_persistenceError.clear();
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
    if (m_path.isEmpty())
        return;

    const SealedFile::Content content = m_file.read();
    if (m_file.state() != SealedFile::State::Read) {
        m_persistenceError = kLoadError;
        return;
    }
    if (content.bytes.isEmpty())
        return;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(content.bytes, &parseError);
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
    if (!content.sealed && m_ownerAssigned && !m_entries.isEmpty())
        save();
}

bool ClipboardHistory::save() {
    if (m_path.isEmpty()) {
        m_persistenceError = kSaveError;
        return false;
    }

    // Still the load error, which says what is wrong.
    if (!catchUp())
        return false;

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

    if (!m_file.write(QJsonDocument(root).toJson(QJsonDocument::Compact))) {
        m_persistenceError = kSaveError;
        return false;
    }
    m_persistenceError.clear();
    return true;
}

} // namespace Kivi
