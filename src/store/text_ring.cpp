#include "store/text_ring.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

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

TextRing::TextRing(const QString &path, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_file(path, u"text-ring"_s, timings) {
    connect(&m_file, &SealedFile::keyringOpened, this, &TextRing::retry);
    catchUp();
}

void TextRing::setScope(const std::optional<AccountScope> &scope) {
    m_scope = scope;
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
    const Entry next{*m_scope, kept, when};
    const auto same = [this](const Entry &entry) { return entry.scope == *m_scope; };
    if (auto found = std::find_if(m_entries.begin(), m_entries.end(), same); found != m_entries.end())
        *found = next;
    else
        m_entries.append(next);
    // A failed save leaves this text in memory, so the key still pastes it.
    m_behind = true;
    save();
}

QString TextRing::latest() const {
    if (!m_scope)
        return {};
    for (const Entry &entry : m_entries) {
        if (entry.scope == *m_scope)
            return entry.text;
    }
    return {};
}

bool TextRing::purge(const DeletionPurge &purge) {
    if (!purge.beforeUtc.isValid() || purge.owner.isEmpty())
        return false;
    const auto named = [&purge](const Entry &entry) {
        return purgeMatches(entry.scope, purge)
               && (!entry.at.isValid() || entry.at.toUTC() < purge.beforeUtc.toUTC());
    };
    // Memory first, then again over whatever the file still adds to it.
    m_behind = m_entries.removeIf(named) > 0 || m_behind;
    if (!catchUp())
        return false;
    // Nothing can open it, so deleting it is all there is to delete.
    if (m_file.state() == SealedFile::State::Lost && !m_file.remove())
        return false;
    m_behind = m_entries.removeIf(named) > 0 || m_behind;
    return !m_behind || save();
}

bool TextRing::catchUp() {
    if (m_file.state() != SealedFile::State::Unreadable)
        return true;
    const SealedFile::Content content = m_file.read();
    if (m_file.state() == SealedFile::State::Unreadable)
        return false;
    const QList<Entry> newer = m_entries;
    for (const QJsonValue &value : QJsonDocument::fromJson(content.bytes).array()) {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.scope.userId = object.value(u"userId"_s).toString();
        entry.scope.orgId = object.value(u"orgId"_s).toString();
        entry.scope.workspaceId = object.value(u"workspaceId"_s).toString();
        entry.text = object.value(u"text"_s).toString().left(kMaxChars);
        entry.at = timeFrom(object.value(u"at"_s));
        const auto same = [&entry](const Entry &other) { return other.scope == entry.scope; };
        if (entry.scope.userId.isEmpty() || entry.text.isEmpty() || std::any_of(newer.begin(), newer.end(), same))
            continue;
        m_entries.append(entry);
    }
    return true;
}

bool TextRing::save() {
    if (!catchUp())
        return false;
    QJsonArray array;
    for (const Entry &entry : m_entries) {
        array.append(QJsonObject{{u"userId"_s, entry.scope.userId},
                                 {u"orgId"_s, entry.scope.orgId},
                                 {u"workspaceId"_s, entry.scope.workspaceId},
                                 {u"text"_s, entry.text},
                                 {u"at"_s, entry.at.toUTC().toString(Qt::ISODateWithMs)}});
    }
    const bool saved = array.isEmpty() ? m_file.remove()
                                       : m_file.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
    m_behind = !saved;
    return saved;
}

void TextRing::retry() {
    if (m_behind)
        save();
    else
        catchUp();
}

} // namespace kivi::store
