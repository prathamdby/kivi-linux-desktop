#include "store/text_ring.h"

#include "store/securestore.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace kivi::store {

namespace {

QDateTime timeFrom(const QJsonValue &value) {
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

bool purgeMatches(const AccountScope &scope, const DeletionPurge &purge) {
    if (scope.userId != purge.owner)
        return false;
    if (purge.accountWide)
        return true;
    return scope.orgId == purge.orgId && scope.workspaceId == purge.workspaceId;
}

} // namespace

TextRing::TextRing(const QString &path) : m_path(path) {
    load();
}

void TextRing::setScope(const std::optional<AccountScope> &scope) {
    if (m_scope == scope)
        return;
    m_scope = scope;
    m_text.clear();
    if (!scope.has_value())
        return;
    for (const Entry &entry : m_entries) {
        if (entry.scope == *scope)
            m_text = entry.text;
    }
}

void TextRing::setIncognito(bool incognito) {
    m_incognito = incognito;
}

void TextRing::remember(const QString &text, const QDateTime &at) {
    if (!m_scope.has_value() || m_incognito || text.trimmed().isEmpty())
        return;
    const QString kept = text.left(kMaxChars);
    const QDateTime when = at.isValid() ? at.toUTC() : QDateTime::currentDateTimeUtc();
    for (const Entry &entry : m_entries) {
        if (entry.scope == *m_scope && entry.text == kept && entry.at.toUTC() == when)
            return;
    }
    Entry next{*m_scope, kept, when};
    bool replaced = false;
    for (Entry &entry : m_entries) {
        if (!(entry.scope == *m_scope))
            continue;
        entry = next;
        replaced = true;
        break;
    }
    if (!replaced)
        m_entries.append(next);
    // A failed save leaves this text in memory, so the key still pastes it.
    m_text = kept;
    save();
}

QString TextRing::latest() const {
    return m_scope.has_value() ? m_text : QString();
}

bool TextRing::purge(const DeletionPurge &purge) {
    if (!purge.beforeUtc.isValid() || purge.owner.isEmpty())
        return false;
    QList<Entry> kept;
    kept.reserve(m_entries.size());
    for (const Entry &entry : m_entries) {
        const bool named = purgeMatches(entry.scope, purge);
        const bool old = !entry.at.isValid() || entry.at.toUTC() < purge.beforeUtc.toUTC();
        if (named && old)
            continue;
        kept.append(entry);
    }
    if (kept.size() == m_entries.size())
        return true;
    const QList<Entry> previous = m_entries;
    m_entries = kept;
    if (!save()) {
        m_entries = previous;
        return false;
    }
    if (m_scope.has_value() && purgeMatches(*m_scope, purge)) {
        m_text.clear();
        for (const Entry &entry : m_entries) {
            if (entry.scope == *m_scope)
                m_text = entry.text;
        }
    }
    return true;
}

void TextRing::load() {
    m_entries.clear();
    QFile file(m_path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return;
    QByteArray raw = file.readAll();
    if (Kivi::SecureStore::isEncrypted(raw)) {
        QByteArray plain;
        if (!Kivi::SecureStore::decrypt(raw, Kivi::SecureStore::dataKey(u"text-ring"_s), &plain))
            return;
        raw = plain;
    }
    const QJsonDocument document = QJsonDocument::fromJson(raw);
    if (!document.isArray())
        return;
    for (const QJsonValue &value : document.array()) {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.scope.userId = object.value(u"userId"_s).toString();
        entry.scope.orgId = object.value(u"orgId"_s).toString();
        entry.scope.workspaceId = object.value(u"workspaceId"_s).toString();
        entry.text = object.value(u"text"_s).toString().left(kMaxChars);
        entry.at = timeFrom(object.value(u"at"_s));
        if (entry.scope.userId.isEmpty() || entry.text.isEmpty())
            continue;
        m_entries.append(entry);
    }
}

bool TextRing::save() {
    if (m_path.isEmpty())
        return false;
    QJsonArray array;
    for (const Entry &entry : m_entries) {
        array.append(QJsonObject{{u"userId"_s, entry.scope.userId},
                                 {u"orgId"_s, entry.scope.orgId},
                                 {u"workspaceId"_s, entry.scope.workspaceId},
                                 {u"text"_s, entry.text},
                                 {u"at"_s, entry.at.toUTC().toString(Qt::ISODateWithMs)}});
    }
    const QByteArray payload = Kivi::SecureStore::encrypt(QJsonDocument(array).toJson(QJsonDocument::Compact),
                                                          Kivi::SecureStore::dataKey(u"text-ring"_s));
    QSaveFile output(m_path);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return output.write(payload) == payload.size() && output.commit();
}

} // namespace kivi::store
