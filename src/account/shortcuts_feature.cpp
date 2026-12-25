#include "account/shortcuts_feature.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>

#include <algorithm>

namespace Kivi {

namespace {

bool isNewline(QChar c) {
    const ushort u = c.unicode();
    return u == '\n' || u == '\r' || u == '\v' || u == '\f' || u == 0x85 || u == 0x2028 || u == 0x2029;
}

bool isSpaceOrNewline(QChar c) {
    return c.isSpace() || isNewline(c);
}

bool isLetterOrNumberCodePoint(uint codePoint) {
    return QChar::isLetter(codePoint) || QChar::isNumber(codePoint);
}

bool clusterIsLetterOrNumber(const QString &cluster) {
    const QVector<uint> ucs = cluster.toUcs4();
    if (ucs.isEmpty())
        return false;
    return isLetterOrNumberCodePoint(ucs.first());
}

QString spacedCount(int n) {
    return QLocale(QLocale::English, QLocale::UnitedStates).toString(n);
}

struct FoldUnit {
    QChar ch;
    int originStart = 0;
    int originEnd = 0;
};

QVector<FoldUnit> foldUnits(const QString &text) {
    QVector<FoldUnit> units;
    for (int i = 0; i < text.size();) {
        const int start = i;
        char32_t codePoint = text.at(i).unicode();
        int step = 1;
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            codePoint = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
            step = 2;
        }
        i += step;
        const QString piece = QString::fromUcs4(&codePoint, 1)
                                  .normalized(QString::NormalizationForm_D)
                                  .toLower()
                                  .normalized(QString::NormalizationForm_D);
        bool emitted = false;
        for (const QChar ch : piece) {
            if (ch.category() == QChar::Mark_NonSpacing)
                continue;
            FoldUnit unit;
            unit.ch = ch;
            unit.originStart = start;
            unit.originEnd = i;
            units.append(unit);
            emitted = true;
        }
        if (!emitted && !units.isEmpty())
            units.last().originEnd = i;
    }
    return units;
}

QString foldedFrom(const QVector<FoldUnit> &units) {
    QString out;
    out.reserve(units.size());
    for (const FoldUnit &unit : units)
        out.append(unit.ch);
    return out;
}

} // namespace

ShortcutItem shortcutFromJson(const QJsonObject &object) {
    ShortcutItem item;
    item.id = object.value(QStringLiteral("id")).toString();
    item.trigger = object.value(QStringLiteral("trigger")).toString();
    item.replacement = object.value(QStringLiteral("replacement")).toString();
    item.description = object.value(QStringLiteral("description")).toString();
    item.active = object.value(QStringLiteral("is_active")).toBool(true);
    item.createdAt = QDateTime::fromString(object.value(QStringLiteral("created_at")).toString(), Qt::ISODateWithMs);
    item.updatedAt = QDateTime::fromString(object.value(QStringLiteral("updated_at")).toString(), Qt::ISODateWithMs);
    return item;
}

ShortcutPage shortcutPageFromJson(const QJsonObject &object) {
    ShortcutPage page;
    for (const QJsonValue &value : object.value(QStringLiteral("shortcuts")).toArray())
        page.shortcuts.append(shortcutFromJson(value.toObject()));
    page.nextCursor = object.value(QStringLiteral("next_cursor")).toString();
    page.hasMore = object.value(QStringLiteral("has_more")).toBool(false);
    page.hasActiveCount = object.contains(QStringLiteral("active_count"));
    page.hasActiveLimit = object.contains(QStringLiteral("active_limit"));
    page.activeCount = object.value(QStringLiteral("active_count")).toInt(0);
    page.activeLimit = object.value(QStringLiteral("active_limit")).toInt(500);
    if (!page.hasActiveCount && page.hasActiveCount == false) {
        int active = 0;
        for (const ShortcutItem &item : page.shortcuts)
            if (item.active)
                ++active;
        page.activeCount = active;
    }
    if (page.activeLimit <= 0)
        page.activeLimit = 500;
    return page;
}

QString normalizeShortcutText(const QString &value) {
    QString out;
    bool gap = false;
    const QString lowered = value.toLower();
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, lowered);
    int start = 0;
    while (finder.toNextBoundary() != -1) {
        const int end = finder.position();
        QString cluster = lowered.mid(start, end - start);
        start = end;
        if (cluster == QStringLiteral("‘") || cluster == QStringLiteral("’"))
            cluster = QStringLiteral("'");
        else if (cluster == QStringLiteral("“") || cluster == QStringLiteral("”"))
            cluster = QStringLiteral("\"");
        if (clusterIsLetterOrNumber(cluster) || cluster == QStringLiteral("'") || cluster == QStringLiteral("\"")) {
            if (gap && !out.isEmpty())
                out.append(QLatin1Char(' '));
            out.append(cluster);
            gap = false;
        } else {
            gap = true;
        }
    }
    return out;
}

QString shortcutFold(const QString &value) {
    return foldedFrom(foldUnits(value));
}

bool shortcutContains(const QString &text, const QString &query) {
    if (query.isEmpty())
        return true;
    const QString needle = foldedFrom(foldUnits(query));
    if (needle.isEmpty())
        return false;
    return foldedFrom(foldUnits(text)).contains(needle);
}

bool shortcutMatches(const ShortcutItem &shortcut, const QString &query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty())
        return true;
    if (shortcutContains(shortcut.trigger, trimmed))
        return true;
    if (shortcutContains(shortcut.replacement, trimmed))
        return true;
    const QString heard = normalizeShortcutText(trimmed);
    if (!heard.isEmpty())
        return normalizeShortcutText(shortcut.trigger).contains(heard);
    return false;
}

QVector<ShortcutRange> shortcutMatchRanges(const QString &text, const QString &query) {
    QVector<ShortcutRange> ranges;
    if (query.isEmpty())
        return ranges;
    const QVector<FoldUnit> hay = foldUnits(text);
    const QVector<FoldUnit> needleUnits = foldUnits(query);
    if (needleUnits.isEmpty())
        return ranges;
    const QString hayFold = foldedFrom(hay);
    const QString needle = foldedFrom(needleUnits);
    int from = 0;
    while (from <= hayFold.size() - needle.size()) {
        const int found = hayFold.indexOf(needle, from);
        if (found < 0)
            break;
        ShortcutRange range;
        range.start = hay.at(found).originStart;
        range.length = hay.at(found + needle.size() - 1).originEnd - range.start;
        if (range.length > 0)
            ranges.append(range);
        from = found + needle.size();
    }
    return ranges;
}

QVector<ShortcutHighlightSegment> shortcutHighlightSegments(const QString &text, const QString &query) {
    QVector<ShortcutHighlightSegment> segments;
    const QVector<ShortcutRange> ranges = shortcutMatchRanges(text, query);
    int cursor = 0;
    for (const ShortcutRange &range : ranges) {
        if (range.start > cursor) {
            ShortcutHighlightSegment plain;
            plain.text = text.mid(cursor, range.start - cursor);
            plain.match = false;
            segments.append(plain);
        }
        ShortcutHighlightSegment matched;
        matched.text = text.mid(range.start, range.length);
        matched.match = true;
        segments.append(matched);
        cursor = range.start + range.length;
    }
    if (cursor < text.size()) {
        ShortcutHighlightSegment tail;
        tail.text = text.mid(cursor);
        tail.match = false;
        segments.append(tail);
    }
    if (segments.isEmpty() && !text.isEmpty()) {
        ShortcutHighlightSegment whole;
        whole.text = text;
        segments.append(whole);
    }
    return segments;
}

QString trimSpaceAndTab(const QString &line) {
    int start = 0;
    int end = line.size();
    while (start < end && (line.at(start) == QLatin1Char(' ') || line.at(start) == QLatin1Char('\t')))
        ++start;
    while (end > start && (line.at(end - 1) == QLatin1Char(' ') || line.at(end - 1) == QLatin1Char('\t')))
        --end;
    return line.mid(start, end - start);
}

QString shortcutPreview(const QString &text) {
    QStringList lines;
    QString current;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (isNewline(ch)) {
            const QString trimmed = trimSpaceAndTab(current);
            if (!trimmed.isEmpty())
                lines.append(trimmed);
            current.clear();
        } else {
            current.append(ch);
        }
    }
    const QString trimmed = trimSpaceAndTab(current);
    if (!trimmed.isEmpty())
        lines.append(trimmed);
    return lines.join(QLatin1Char('\n'));
}

QString shortcutExcerpt(const QString &text, const QString &query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty())
        return text;
    const QVector<ShortcutRange> ranges = shortcutMatchRanges(text, trimmed);
    if (ranges.isEmpty())
        return text;
    const int originalMatch = ranges.first().start;
    const QString before = text.left(originalMatch);
    int newlines = 0;
    int lastNewline = -1;
    for (int i = 0; i < before.size(); ++i) {
        if (isNewline(before.at(i))) {
            if (!(before.at(i) == QLatin1Char('\n') && i > 0 && before.at(i - 1) == QLatin1Char('\r'))) {
                ++newlines;
                lastNewline = i;
            }
        }
    }
    const int lineStart = lastNewline + 1;
    const int beforeOnLine = originalMatch - lineStart;
    if (newlines < 2 && beforeOnLine < 80)
        return text;
    int start = originalMatch - std::min(24, beforeOnLine);
    if (start > 0 && text.at(start).isLowSurrogate())
        --start;
    if (start > lineStart) {
        const int space = text.mid(start, originalMatch - start).indexOf(QLatin1Char(' '));
        if (space >= 0)
            start += space + 1;
    }
    return QStringLiteral("…") + text.mid(start);
}

QString shortcutPrefix(const QString &value, int count) {
    if (value.size() <= count)
        return value;
    if (count <= 0)
        return QString();
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, value);
    finder.toStart();
    int kept = 0;
    int pos = 0;
    while (kept < count) {
        const int next = finder.toNextBoundary();
        if (next < 0)
            return value;
        pos = next;
        ++kept;
    }
    return value.left(pos);
}

QString shortcutRowPreview(const QString &text, const QString &query) {
    return shortcutPreview(shortcutPrefix(shortcutExcerpt(text, query), kShortcutRowCharacters));
}

QString shortcutShort(const QString &value, int limit) {
    QStringList tokens;
    QString current;
    for (int i = 0; i < value.size(); ++i) {
        const QChar ch = value.at(i);
        if (isSpaceOrNewline(ch)) {
            if (!current.isEmpty()) {
                tokens.append(current);
                current.clear();
            }
        } else {
            current.append(ch);
        }
    }
    if (!current.isEmpty())
        tokens.append(current);
    const QString joined = tokens.join(QLatin1Char(' '));
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, joined);
    int graphemes = 0;
    while (finder.toNextBoundary() != -1)
        ++graphemes;
    if (graphemes <= limit)
        return joined;
    return shortcutPrefix(joined, limit - 1).trimmed() + QStringLiteral("…");
}

int shortcutScalarCount(const QString &value) {
    return value.toUcs4().size();
}

QString shortcutClamp(const QString &value, int limit) {
    if (shortcutScalarCount(value) <= limit)
        return value;
    int scalars = 0;
    int length = 0;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, value);
    int previous = 0;
    while (finder.toNextBoundary() != -1) {
        const int end = finder.position();
        const int add = shortcutScalarCount(value.mid(previous, end - previous));
        if (scalars + add > limit)
            break;
        scalars += add;
        length = end;
        previous = end;
    }
    return value.left(length);
}

QString shortcutTextCountLabel(int scalars) {
    if (scalars < kShortcutTextCountFrom)
        return QString();
    if (scalars >= kShortcutTextLimit)
        return QStringLiteral("16,000 characters is the most a shortcut can hold.");
    return spacedCount(scalars) + QStringLiteral(" of 16,000 characters");
}

QString shortcutMatchCountLabel(int count) {
    return spacedCount(count) + (count == 1 ? QStringLiteral(" shortcut") : QStringLiteral(" shortcuts"));
}

ShortcutTriggerNote shortcutTriggerNote(const QString &draftId, const QString &trigger,
                                        const QVector<ShortcutItem> &shortcuts) {
    ShortcutTriggerNote note;
    const QString trimmed = trigger.trimmed();
    if (trimmed.isEmpty())
        return note;
    const QString normalized = normalizeShortcutText(trimmed);
    if (normalized.isEmpty()) {
        note.kind = QStringLiteral("noletters");
        note.message = QStringLiteral("Use at least one letter or number.");
        return note;
    }
    for (const ShortcutItem &item : shortcuts) {
        if (!draftId.isEmpty() && item.id == draftId)
            continue;
        if (normalizeShortcutText(item.trigger) == normalized) {
            note.kind = QStringLiteral("duplicate");
            note.duplicateId = item.id;
            note.message = QStringLiteral("You already have “%1”.").arg(shortcutShort(item.trigger, 48));
            return note;
        }
    }
    if (!normalized.contains(QLatin1Char(' '))) {
        note.kind = QStringLiteral("oneword");
        note.message = QStringLiteral("Kivi will type this every time you say “%1” on its own. Two or three words are safer.")
                           .arg(shortcutShort(trimmed, 32));
        return note;
    }
    return note;
}

bool shortcutCanSave(const QString &trigger, const QString &text, bool isNew, bool dirty,
                     bool canCreate, const ShortcutTriggerNote &note) {
    if (trigger.trimmed().isEmpty() || text.trimmed().isEmpty())
        return false;
    if (note.kind == QLatin1String("duplicate") || note.kind == QLatin1String("noletters"))
        return false;
    if (!isNew)
        return dirty;
    return canCreate;
}

QString shortcutAtLimitCopy(int limit) {
    return QStringLiteral("You have %1 shortcuts, the most Kivi keeps. Delete one to add another.")
        .arg(spacedCount(limit));
}

QString shortcutDeletedCopy(const QString &trigger) {
    return QStringLiteral("Deleted “%1”").arg(shortcutShort(trigger));
}

QString shortcutDeleteFailedCopy(const QString &trigger) {
    return QStringLiteral("We couldn’t delete “%1”. Try again.").arg(shortcutShort(trigger));
}

QString shortcutGoneCopy() {
    return QStringLiteral("This shortcut was deleted. Copy your text, then add it again.");
}

ShortcutSaveOutcome shortcutSaveOutcome(int status, const QString &body, bool editGone) {
    if (editGone)
        return ShortcutSaveOutcome::Gone;
    if (body == QStringLiteral("That spoken phrase is already in use."))
        return ShortcutSaveOutcome::Duplicate;
    if (body == QStringLiteral("You've reached the shortcut limit."))
        return ShortcutSaveOutcome::Limit;
    if (status != 409)
        return ShortcutSaveOutcome::Failed;
    if (body.toLower().contains(QStringLiteral("limit")))
        return ShortcutSaveOutcome::Limit;
    return ShortcutSaveOutcome::Duplicate;
}

QString shortcutLoadMoreFailedCopy() {
    return QStringLiteral("We couldn’t load more shortcuts.");
}

QString shortcutNoMatchTitle(const QString &query) {
    return QStringLiteral("No shortcuts match “%1”").arg(shortcutShort(query.trimmed(), 48));
}

QString shortcutNoMatchAdd(const QString &query) {
    return QStringLiteral("Add “%1”").arg(shortcutShort(query.trimmed(), 32));
}

bool shortcutListAttemptMatches(int mutationsAtFetch, int mutationsNow) {
    return mutationsAtFetch == mutationsNow;
}

bool shortcutListAttemptsExhausted(int attempt) {
    return attempt >= kShortcutListRetryAttempts;
}

bool shortcutLoadAllContinues(int pagesFetched, bool hasMore, bool failed) {
    return hasMore && !failed && pagesFetched < kShortcutLoadAllPages;
}

bool shortcutRefreshNeedsTail(bool firstHasMore, int localCount, int firstCount) {
    return firstHasMore && localCount > firstCount;
}

QString shortcutSaveErrorMessage(int status, const QString &body, bool isNew, int limit, bool editGone) {
    const ShortcutSaveOutcome outcome = shortcutSaveOutcome(status, body, editGone);
    if (outcome == ShortcutSaveOutcome::Gone)
        return shortcutGoneCopy();
    if (outcome == ShortcutSaveOutcome::Limit)
        return QStringLiteral("You have %1 shortcuts, the most Kivi keeps. Delete one to add this.")
            .arg(spacedCount(limit));
    if (outcome == ShortcutSaveOutcome::Duplicate)
        return QStringLiteral("You already have a shortcut with this phrase. Try another one.");
    return isNew ? QStringLiteral("We couldn’t add this shortcut. It’s still here, so try again.")
                 : QStringLiteral("We couldn’t save your changes. They’re still here, so try again.");
}

QJsonObject shortcutCreateRequest(const QString &trigger, const QString &replacement,
                                  const QString &creationId, const QString &description) {
    QJsonObject body;
    body.insert(QStringLiteral("creation_id"), creationId);
    body.insert(QStringLiteral("trigger"), trigger.trimmed());
    body.insert(QStringLiteral("replacement"), replacement);
    body.insert(QStringLiteral("description"), description.trimmed());
    return body;
}

QJsonObject shortcutEditRequest(const ShortcutItem &base, const QString &trigger,
                                const QString &replacement, const QString &description) {
    QJsonObject body;
    if (trigger.trimmed() != base.trigger.trimmed())
        body.insert(QStringLiteral("trigger"), trigger.trimmed());
    if (replacement != base.replacement)
        body.insert(QStringLiteral("replacement"), replacement);
    if (description.trimmed() != base.description.trimmed())
        body.insert(QStringLiteral("description"), description.trimmed());
    return body;
}

void ShortcutsModel::installFirstPage(const ShortcutPage &page) {
    m_items = page.shortcuts;
    m_nextCursor = page.nextCursor;
    m_hasMore = page.hasMore;
    m_activeCount = page.activeCount;
    m_activeLimit = page.activeLimit > 0 ? page.activeLimit : 500;
}

void ShortcutsModel::mergeFirstPage(const ShortcutPage &page) {
    int foundIndex = -1;
    if (page.hasMore && !page.shortcuts.isEmpty()) {
        const QString lastId = page.shortcuts.last().id;
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items.at(i).id == lastId) {
                foundIndex = i;
                break;
            }
        }
    }
    if (foundIndex < 0 || foundIndex + 1 >= m_items.size()) {
        installFirstPage(page);
        return;
    }
    QSet<QString> fresh;
    for (const ShortcutItem &item : page.shortcuts)
        fresh.insert(item.id);
    QVector<ShortcutItem> merged = page.shortcuts;
    for (int i = foundIndex + 1; i < m_items.size(); ++i) {
        if (!fresh.contains(m_items.at(i).id))
            merged.append(m_items.at(i));
    }
    m_items = merged;
    m_nextCursor = page.nextCursor;
    m_hasMore = page.hasMore;
    m_activeCount = page.activeCount;
    m_activeLimit = page.activeLimit > 0 ? page.activeLimit : 500;
}

bool ShortcutsModel::appendPage(const ShortcutPage &page) {
    QSet<QString> existing;
    for (const ShortcutItem &item : m_items)
        existing.insert(item.id);
    for (const ShortcutItem &item : page.shortcuts) {
        if (!existing.contains(item.id)) {
            existing.insert(item.id);
            m_items.append(item);
        }
    }
    m_nextCursor = page.nextCursor;
    m_hasMore = page.hasMore;
    m_activeCount = page.activeCount;
    if (page.activeLimit > 0)
        m_activeLimit = page.activeLimit;
    return true;
}

bool ShortcutsModel::reconcileRefresh(const ShortcutPage &first, const QVector<ShortcutPage> &tail,
                                      bool tailComplete) {
    if (!tailComplete || tail.size() > kShortcutRefreshTailPages)
        return false;
    QSet<QString> firstIds;
    QVector<ShortcutItem> merged = first.shortcuts;
    for (const ShortcutItem &item : first.shortcuts)
        firstIds.insert(item.id);
    QSet<QString> seen;
    for (const ShortcutPage &page : tail) {
        for (const ShortcutItem &item : page.shortcuts) {
            if (firstIds.contains(item.id) || seen.contains(item.id))
                continue;
            seen.insert(item.id);
            merged.append(item);
        }
    }
    m_items = merged;
    m_nextCursor = tail.isEmpty() ? first.nextCursor : tail.last().nextCursor;
    m_hasMore = false;
    return true;
}

bool ShortcutsModel::canLoadMore() const {
    return m_hasMore && !m_nextCursor.isEmpty();
}

QVector<ShortcutItem> ShortcutsModel::visibleItems() const {
    QVector<ShortcutItem> visible;
    for (const ShortcutItem &item : m_items) {
        if (m_pendingDeletes.contains(item.id))
            continue;
        if (!m_query.trimmed().isEmpty() && !shortcutMatches(item, m_query))
            continue;
        visible.append(item);
    }
    return visible;
}

const ShortcutItem *ShortcutsModel::shortcut(const QString &id) const {
    for (const ShortcutItem &item : m_items)
        if (item.id == id)
            return &item;
    return nullptr;
}

void ShortcutsModel::setCounts(int activeCount, int activeLimit) {
    m_activeCount = activeCount;
    if (activeLimit > 0)
        m_activeLimit = activeLimit;
}

void ShortcutsModel::setQuery(const QString &query) {
    if (m_query == query)
        return;
    m_query = query;
    if (!query.trimmed().isEmpty())
        m_selectedId.clear();
}

QStringList ShortcutsModel::waitingDeleteIds() const {
    return m_waiting.keys();
}

bool ShortcutsModel::deleteShortcut(const QString &id, bool moveSelection) {
    const ShortcutItem *item = shortcut(id);
    if (!item || m_pendingDeletes.contains(id))
        return false;
    if (m_saving && m_savingId == id)
        return false;
    const QStringList visibleBefore = [this]() {
        QStringList ids;
        for (const ShortcutItem &i : visibleItems())
            ids.append(i.id);
        return ids;
    }();
    if (!moveSelection)
        m_selectedId.clear();
    else if (m_selectedId == id)
        adjustSelectionAfterRemoval(id, visibleBefore);
    m_pendingDeletes.append(id);
    m_waiting.insert(id, item->trigger);
    return true;
}

bool ShortcutsModel::undoDelete(const QString &id) {
    QString target = id;
    if (target.isEmpty()) {
        for (int i = m_pendingDeletes.size() - 1; i >= 0; --i) {
            if (m_waiting.contains(m_pendingDeletes.at(i))) {
                target = m_pendingDeletes.at(i);
                break;
            }
        }
    }
    if (target.isEmpty() || !m_waiting.remove(target))
        return false;
    m_pendingDeletes.removeAll(target);
    m_selectedId = target;
    return true;
}

bool ShortcutsModel::startDeleteCommit(const QString &id) {
    if (!m_waiting.contains(id))
        return false;
    m_waiting.remove(id);
    return true;
}

ShortcutPage ShortcutsModel::flushPendingDeletes() {
    ShortcutPage page;
    for (const QString &id : m_pendingDeletes) {
        if (!m_waiting.contains(id))
            continue;
        const QString trigger = m_waiting.take(id);
        ShortcutItem item;
        item.id = id;
        item.trigger = trigger;
        page.shortcuts.append(item);
    }
    return page;
}

bool ShortcutsModel::finishDelete(const QString &id, bool removedOnServer) {
    const bool wasPending = m_pendingDeletes.removeOne(id);
    m_waiting.remove(id);
    if (!wasPending)
        return false;
    const ShortcutItem *item = shortcut(id);
    if (!removedOnServer) {
        if (item)
            lastDeleteError = shortcutDeleteFailedCopy(item->trigger);
        return false;
    }
    if (item) {
        const bool active = item->active;
        const QStringList visibleBefore = [this]() {
            QStringList ids;
            for (const ShortcutItem &i : visibleItems())
                ids.append(i.id);
            return ids;
        }();
        if (m_selectedId == id)
            adjustSelectionAfterRemoval(id, visibleBefore);
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items.at(i).id == item->id) {
                m_items.removeAt(i);
                break;
            }
        }
        if (active)
            m_activeCount = std::max(0, m_activeCount - 1);
    }
    return true;
}

void ShortcutsModel::setSaving(bool saving, const QString &id) {
    m_saving = saving;
    m_savingId = saving ? id : QString();
}

void ShortcutsModel::applyCreate(const ShortcutItem &item) {
    for (const ShortcutItem &existing : m_items) {
        if (existing.id == item.id) {
            m_selectedId = item.id;
            return;
        }
    }
    m_items.prepend(item);
    if (item.active)
        ++m_activeCount;
    m_selectedId = item.id;
    ++m_mutations;
    if (!m_query.trimmed().isEmpty() && !shortcutMatches(item, m_query))
        m_query.clear();
}

bool ShortcutsModel::applyEdit(const ShortcutItem &updated) {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == updated.id) {
            m_items[i] = updated;
            m_selectedId = updated.id;
            ++m_mutations;
            if (!m_query.trimmed().isEmpty() && !shortcutMatches(updated, m_query))
                m_query.clear();
            return true;
        }
    }
    return false;
}

bool ShortcutsModel::removeShortcut(const QString &id) {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == id) {
            const bool active = m_items.at(i).active;
            const QStringList visibleBefore = [this]() {
                QStringList ids;
                for (const ShortcutItem &i : visibleItems())
                    ids.append(i.id);
                return ids;
            }();
            if (m_selectedId == id)
                adjustSelectionAfterRemoval(id, visibleBefore);
            m_items.removeAt(i);
            if (active)
                m_activeCount = std::max(0, m_activeCount - 1);
            ++m_mutations;
            return true;
        }
    }
    return false;
}

void ShortcutsModel::adjustSelectionAfterRemoval(const QString &id, const QStringList &visibleBefore) {
    const int index = visibleBefore.indexOf(id);
    const QStringList after = [&]() {
        QStringList ids = visibleBefore;
        if (index >= 0)
            ids.removeAt(index);
        return ids;
    }();
    if (after.isEmpty()) {
        m_selectedId.clear();
        return;
    }
    const int nextIndex = std::max(0, std::min(index < 0 ? 0 : index, int(after.size()) - 1));
    m_selectedId = after.at(nextIndex);
}

} // namespace Kivi
