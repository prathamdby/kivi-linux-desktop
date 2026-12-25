#include "store/kivi_text_ring.h"

#include "store/securestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>

namespace Kivi {

namespace {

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

QJsonValue readField(const QJsonObject &object, const char *lower, const char *upper) {
    const QString name = QString::fromLatin1(lower);
    if (object.contains(name))
        return object.value(name);
    return object.value(QString::fromLatin1(upper));
}

bool hasField(const QJsonObject &object, const char *lower, const char *upper) {
    return object.contains(QString::fromLatin1(lower)) || object.contains(QString::fromLatin1(upper));
}

QString readString(const QJsonObject &object, const char *lower, const char *upper) {
    const QJsonValue value = readField(object, lower, upper);
    return value.isString() ? value.toString() : QString();
}

} // namespace

KiviTextRing::KiviTextRing(const QString &storagePath, QObject *parent)
    : QObject(parent), m_path(storagePath) {}

QString KiviTextRing::sidecarPathFor(const QString &clipboardHistoryPath) {
    return clipboardHistoryPath + QStringLiteral(".kivi");
}

void KiviTextRing::setCrypto(const KiviRingCrypto &crypto) {
    m_crypto = crypto;
}

void KiviTextRing::setClock(std::function<QDateTime()> now) {
    m_now = std::move(now);
}

KiviRingScope KiviTextRing::scope() const {
    return m_scope;
}

bool KiviTextRing::incognito() const {
    return m_incognito;
}

void KiviTextRing::setIncognito(bool incognito) {
    m_incognito = incognito;
}

QString KiviTextRing::persistenceError() const {
    return m_persistenceError;
}

int KiviTextRing::count() const {
    return static_cast<int>(m_entries.size());
}

QStringList KiviTextRing::entryTexts() const {
    QStringList texts;
    for (const Entry &entry : m_entries)
        texts.append(entry.text);
    return texts;
}

quint64 KiviTextRing::epoch() const {
    return m_epoch;
}

quint64 KiviTextRing::generation() const {
    return m_generation;
}

QString KiviTextRing::normalizeText(const QString &text) {
    QString normalized = text.normalized(QString::NormalizationForm_C);
    int end = normalized.size();
    while (end > 0 && normalized.at(end - 1).isSpace())
        --end;
    normalized.truncate(end);
    return normalized;
}

KiviRingCrypto KiviTextRing::resolvedCrypto() const {
    KiviRingCrypto crypto = m_crypto;
    if (!crypto.encrypt) {
        crypto.encrypt = [](const QByteArray &plain) {
            return SecureStore::encrypt(plain, SecureStore::dataKey(QStringLiteral("clipboard")));
        };
    }
    if (!crypto.decrypt) {
        crypto.decrypt = [](const QByteArray &cipher, QByteArray *plain) {
            return SecureStore::decrypt(cipher, SecureStore::dataKey(QStringLiteral("clipboard")), plain);
        };
    }
    if (!crypto.isEncrypted) {
        crypto.isEncrypted = [](const QByteArray &bytes) { return SecureStore::isEncrypted(bytes); };
    }
    return crypto;
}

QDateTime KiviTextRing::nowUtc() const {
    const QDateTime value = m_now ? m_now() : QDateTime::currentDateTimeUtc();
    return value.isValid() ? value.toUTC() : QDateTime::currentDateTimeUtc();
}

void KiviTextRing::setScope(const KiviRingScope &scope) {
    const KiviRingScope next{scope.userId, scope.orgId, scope.workspaceId};
    if (m_scopeAssigned && m_scope == next && m_loaded)
        return;
    const bool scopeChanged = !m_scopeAssigned || !(m_scope == next);
    m_scopeAssigned = true;
    m_scope = next;
    if (scopeChanged)
        ++m_epoch;
    ++m_generation;
    m_entries.clear();
    m_lastKivi.clear();
    m_persistenceError.clear();
    m_loaded = !next.isEmpty();
    if (m_loaded)
        load();
    emit changed();
}

void KiviTextRing::advanceEpoch() {
    ++m_epoch;
}

KiviRingToken KiviTextRing::captureToken() const {
    if (!m_loaded || !m_scopeAssigned || m_scope.isEmpty())
        return KiviRingToken{};
    return KiviRingToken{m_scope, m_epoch, m_generation};
}

bool KiviTextRing::isCurrent(const KiviRingToken &token) const {
    return m_loaded && m_scopeAssigned && token.isValid() && token.scope == m_scope
           && token.epoch == m_epoch && token.generation == m_generation;
}

bool KiviTextRing::recordText(const QString &text, const KiviRingToken &token) {
    if (m_incognito || !isCurrent(token))
        return false;
    if (text.trimmed().isEmpty())
        return false;
    QString normalized = normalizeText(text);
    if (normalized.isEmpty())
        return false;
    if (normalized.size() > MaxTextLength) {
        normalized = normalizeText(normalized.left(MaxTextLength));
        if (normalized.isEmpty())
            return false;
    }

    m_lastKivi = normalized;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (m_entries.at(i).text == normalized)
            m_entries.removeAt(i);
    }
    Entry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.text = normalized;
    entry.createdAt = nowUtc();
    m_entries.prepend(entry);

    int kept = 0;
    qint64 totalBytes = 0;
    const int limit = qMin(static_cast<int>(m_entries.size()), Capacity);
    for (int i = 0; i < limit; ++i) {
        const qint64 bytes = m_entries.at(i).text.toUtf8().size();
        if (totalBytes + bytes > MaxTotalBytes)
            break;
        totalBytes += bytes;
        ++kept;
    }
    while (m_entries.size() > kept)
        m_entries.removeLast();

    save();
    emit changed();
    return true;
}

bool KiviTextRing::recordLatestDictation(const QList<KiviRingDictationRow> &rows,
                                         const KiviRingToken &token) {
    if (m_incognito || !isCurrent(token))
        return false;
    for (const KiviRingDictationRow &row : rows) {
        if (row.ownerId != token.scope.userId || row.orgId != token.scope.orgId
            || row.workspaceId != token.scope.workspaceId) {
            continue;
        }
        if (row.captureMode != QStringLiteral("dictate") && row.captureMode != QStringLiteral("edit")
            && row.captureMode != QStringLiteral("dictateEdit")) {
            continue;
        }
        if (row.text.trimmed().isEmpty())
            continue;
        if (row.status == QStringLiteral("rawOnly") || row.status == QStringLiteral("audioPending"))
            continue;
        return recordText(row.text, token);
    }
    return false;
}

QString KiviTextRing::mostRecent() const {
    if (!m_loaded || !m_scopeAssigned)
        return QString();
    return m_lastKivi;
}

std::optional<KiviRingSnapshot> KiviTextRing::captureMostRecent() const {
    const KiviRingToken token = captureToken();
    if (!token.isValid() || m_lastKivi.isEmpty())
        return std::nullopt;
    return KiviRingSnapshot{m_lastKivi, token};
}

void KiviTextRing::purgeBefore(const QDateTime &beforeUtc) {
    if (!beforeUtc.isValid() || !m_loaded || !m_scopeAssigned || m_scope.isEmpty())
        return;
    const QDateTime cutoff = beforeUtc.toUTC();
    bool backed = false;
    bool backedBefore = false;
    for (const Entry &entry : m_entries) {
        if (entry.text == m_lastKivi) {
            backed = true;
            if (entry.createdAt < cutoff)
                backedBefore = true;
        }
    }
    const bool dropUndatedLast = !m_lastKivi.isEmpty() && !backed;
    bool removedAny = dropUndatedLast;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (m_entries.at(i).createdAt < cutoff) {
            m_entries.removeAt(i);
            removedAny = true;
        }
    }
    if (!removedAny)
        return;
    if (dropUndatedLast || backedBefore)
        m_lastKivi = m_entries.isEmpty() ? QString() : m_entries.first().text;
    ++m_generation;
    if (m_entries.isEmpty() && m_lastKivi.isEmpty()) {
        bool ok = true;
        if (!m_path.isEmpty() && QFile::exists(m_path) && !QFile::remove(m_path))
            ok = false;
        m_persistenceError = ok ? QString() : kDeleteError;
    } else {
        save();
    }
    emit changed();
}

bool KiviTextRing::purgeOwnerBefore(const QString &ownerId, const QDateTime &beforeUtc,
                                    const QString &orgId, const QString &workspaceId,
                                    bool accountWide) {
    if (ownerId.isEmpty() || !beforeUtc.isValid())
        return false;
    if (m_path.isEmpty())
        return true;
    QFile file(m_path);
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray raw = file.readAll();
    file.close();

    const KiviRingCrypto crypto = resolvedCrypto();
    bool encryptedAtRest = false;
    try {
        encryptedAtRest = crypto.isEncrypted(raw);
        if (encryptedAtRest) {
            QByteArray plain;
            if (!crypto.decrypt(raw, &plain))
                return false;
            raw = plain;
        }
    } catch (...) {
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    const QJsonValue ownerValue = readField(root, "owner", "Owner");
    if (!ownerValue.isString() || ownerValue.toString() != ownerId)
        return ownerValue.isString() ? true : false;

    const QString savedOrg = readString(root, "orgId", "OrgId");
    const QString savedWorkspace = readString(root, "workspaceId", "WorkspaceId");
    if (!accountWide && (savedOrg != orgId || savedWorkspace != workspaceId))
        return true;

    const QJsonValue entriesValue = readField(root, "entries", "Entries");
    if (!entriesValue.isUndefined() && !entriesValue.isNull() && !entriesValue.isArray())
        return false;
    const QJsonValue lastValue = readField(root, "lastKivi", "LastKivi");
    if (!lastValue.isUndefined() && !lastValue.isNull() && !lastValue.isString())
        return false;

    const QDateTime cutoff = beforeUtc.toUTC();
    QString savedLast = lastValue.isString() ? normalizeText(lastValue.toString()) : QString();
    if (savedLast.size() > MaxTextLength)
        savedLast = normalizeText(savedLast.left(MaxTextLength));

    struct KeptEntry {
        QString id;
        QString text;
        QDateTime createdAt;
    };
    QList<KeptEntry> kept;
    QStringList originalTexts;
    const QJsonArray entries = entriesValue.toArray();
    bool droppedAny = false;
    for (const QJsonValue &value : entries) {
        if (!value.isObject()) {
            droppedAny = true;
            continue;
        }
        const QJsonObject object = value.toObject();
        const QJsonValue textValue = readField(object, "text", "Text");
        if (!textValue.isString()) {
            droppedAny = true;
            continue;
        }
        const QString rawText = textValue.toString();
        const QString source = readString(object, "source", "Source");
        const QDateTime createdAt = parseIso(readString(object, "createdAt", "CreatedAt"));
        if (rawText.size() > MaxTextLength || (!source.isEmpty() && source != QStringLiteral("kivi"))
            || !createdAt.isValid()) {
            droppedAny = true;
            continue;
        }
        const QString text = normalizeText(rawText);
        if (text.isEmpty()) {
            droppedAny = true;
            continue;
        }
        originalTexts.append(text);
        if (createdAt < cutoff)
            continue;
        KeptEntry entry;
        entry.id = readString(object, "id", "Id");
        if (entry.id.isEmpty())
            entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        entry.text = text;
        entry.createdAt = createdAt;
        kept.append(entry);
    }

    const bool backed = !savedLast.isEmpty() && originalTexts.contains(savedLast);
    const bool keptBacked = kept.end() != std::find_if(kept.cbegin(), kept.cend(), [&](const KeptEntry &entry) {
        return entry.text == savedLast;
    });
    QString newLast;
    if (!savedLast.isEmpty() && backed) {
        if (keptBacked)
            newLast = savedLast;
        else if (!kept.isEmpty())
            newLast = kept.first().text;
    }

    const bool modified = !encryptedAtRest || droppedAny || kept.size() != entries.size()
                          || newLast != savedLast;
    if (!modified)
        return true;

    if (kept.isEmpty() && newLast.isEmpty()) {
        if (!QFile::remove(m_path))
            return false;
    } else {
        QJsonObject out;
        out.insert(QStringLiteral("version"), FormatVersion);
        out.insert(QStringLiteral("owner"), ownerId);
        if (hasField(root, "orgId", "OrgId"))
            out.insert(QStringLiteral("orgId"), savedOrg);
        if (hasField(root, "workspaceId", "WorkspaceId"))
            out.insert(QStringLiteral("workspaceId"), savedWorkspace);
        out.insert(QStringLiteral("lastKivi"),
                   newLast.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(newLast));
        QJsonArray keptArray;
        for (const KeptEntry &entry : kept) {
            QJsonObject object;
            object.insert(QStringLiteral("id"), entry.id);
            object.insert(QStringLiteral("text"), entry.text);
            object.insert(QStringLiteral("source"), QStringLiteral("kivi"));
            object.insert(QStringLiteral("createdAt"), isoString(entry.createdAt));
            keptArray.append(object);
        }
        out.insert(QStringLiteral("entries"), keptArray);
        if (!writePayload(out))
            return false;
    }

    const bool currentMatches = m_loaded && m_scopeAssigned && m_scope.userId == ownerId
                                && (accountWide
                                    || (m_scope.orgId == orgId && m_scope.workspaceId == workspaceId));
    if (currentMatches) {
        ++m_generation;
        load();
        emit changed();
    }
    return true;
}

void KiviTextRing::clear() {
    m_entries.clear();
    m_lastKivi.clear();
    ++m_epoch;
    ++m_generation;
    m_loaded = false;
    bool ok = true;
    if (!m_path.isEmpty()) {
        const QStringList paths{m_path, m_path + QStringLiteral(".tmp")};
        for (const QString &path : paths) {
            if (QFile::exists(path) && !QFile::remove(path))
                ok = false;
        }
    }
    m_persistenceError = ok ? QString() : kDeleteError;
    emit changed();
}

void KiviTextRing::load() {
    m_entries.clear();
    m_lastKivi.clear();
    m_persistenceError.clear();
    if (m_path.isEmpty() || !m_scopeAssigned || m_scope.isEmpty())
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

    const KiviRingCrypto crypto = resolvedCrypto();
    bool encryptedAtRest = false;
    try {
        encryptedAtRest = crypto.isEncrypted(raw);
        if (encryptedAtRest) {
            QByteArray plain;
            if (!crypto.decrypt(raw, &plain)) {
                m_persistenceError = kLoadError;
                return;
            }
            raw = plain;
        }
    } catch (...) {
        m_persistenceError = kLoadError;
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        m_persistenceError = kLoadError;
        return;
    }
    const QJsonObject root = document.object();
    const QJsonValue ownerValue = readField(root, "owner", "Owner");
    if (!ownerValue.isString()) {
        m_persistenceError = kLoadError;
        return;
    }
    if (ownerValue.toString() != m_scope.userId)
        return;

    if (hasField(root, "orgId", "OrgId") || hasField(root, "workspaceId", "WorkspaceId")) {
        const QJsonValue orgValue = readField(root, "orgId", "OrgId");
        const QJsonValue workspaceValue = readField(root, "workspaceId", "WorkspaceId");
        if ((!orgValue.isUndefined() && !orgValue.isString())
            || (!workspaceValue.isUndefined() && !workspaceValue.isString())) {
            m_persistenceError = kLoadError;
            return;
        }
        if (orgValue.toString() != m_scope.orgId || workspaceValue.toString() != m_scope.workspaceId)
            return;
    }

    const QJsonValue entriesValue = readField(root, "entries", "Entries");
    if (!entriesValue.isUndefined() && !entriesValue.isNull() && !entriesValue.isArray()) {
        m_persistenceError = kLoadError;
        return;
    }
    const QJsonValue lastValue = readField(root, "lastKivi", "LastKivi");
    if (!lastValue.isUndefined() && !lastValue.isNull() && !lastValue.isString()) {
        m_persistenceError = kLoadError;
        return;
    }

    const QJsonArray entries = entriesValue.toArray();
    for (const QJsonValue &value : entries) {
        if (m_entries.size() >= Capacity)
            break;
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        const QJsonValue textValue = readField(object, "text", "Text");
        if (!textValue.isString())
            continue;
        const QString rawText = textValue.toString();
        if (rawText.isEmpty() || rawText.size() > MaxTextLength)
            continue;
        const QString source = readString(object, "source", "Source");
        if (!source.isEmpty() && source != QStringLiteral("kivi"))
            continue;
        const QString text = normalizeText(rawText);
        if (text.isEmpty())
            continue;
        const QDateTime createdAt = parseIso(readString(object, "createdAt", "CreatedAt"));
        if (!createdAt.isValid())
            continue;
        Entry entry;
        entry.id = readString(object, "id", "Id");
        if (entry.id.isEmpty())
            entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        entry.text = text;
        entry.createdAt = createdAt;
        m_entries.append(entry);
    }

    if (!m_entries.isEmpty()) {
        m_lastKivi = m_entries.first().text;
    } else if (lastValue.isString() && !lastValue.toString().trimmed().isEmpty()) {
        QString last = normalizeText(lastValue.toString());
        if (last.size() > MaxTextLength)
            last = normalizeText(last.left(MaxTextLength));
        m_lastKivi = last;
    }

    if (!encryptedAtRest)
        save();
}

bool KiviTextRing::save() {
    if (m_path.isEmpty() || !m_scopeAssigned || m_scope.isEmpty()) {
        m_persistenceError = kSaveError;
        return false;
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), FormatVersion);
    root.insert(QStringLiteral("owner"), m_scope.userId);
    root.insert(QStringLiteral("orgId"), m_scope.orgId);
    root.insert(QStringLiteral("workspaceId"), m_scope.workspaceId);
    root.insert(QStringLiteral("lastKivi"),
                m_lastKivi.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(m_lastKivi));
    QJsonArray entries;
    for (const Entry &entry : m_entries) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), entry.id);
        object.insert(QStringLiteral("text"), entry.text);
        object.insert(QStringLiteral("source"), QStringLiteral("kivi"));
        object.insert(QStringLiteral("createdAt"), isoString(entry.createdAt));
        entries.append(object);
    }
    root.insert(QStringLiteral("entries"), entries);
    return writePayload(root);
}

bool KiviTextRing::writePayload(const QJsonObject &root) {
    if (m_path.isEmpty()) {
        m_persistenceError = kSaveError;
        return false;
    }
    const QString directory = QFileInfo(m_path).absolutePath();
    if (!directory.isEmpty() && !QDir().mkpath(directory)) {
        m_persistenceError = kSaveError;
        return false;
    }

    const QByteArray plain = QJsonDocument(root).toJson(QJsonDocument::Compact);
    const KiviRingCrypto crypto = resolvedCrypto();
    QByteArray payload;
    try {
        payload = crypto.encrypt(plain);
    } catch (...) {
        payload.clear();
    }
    bool encrypted = false;
    try {
        encrypted = !payload.isEmpty() && payload != plain && crypto.isEncrypted(payload);
    } catch (...) {
        encrypted = false;
    }
    if (!encrypted) {
        m_persistenceError = kSaveError;
        return false;
    }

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
