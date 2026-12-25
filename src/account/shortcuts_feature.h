#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Kivi {

struct ShortcutItem {
    QString id;
    QString trigger;
    QString replacement;
    QString description;
    bool active = true;
    QDateTime createdAt;
    QDateTime updatedAt;
};

struct ShortcutPage {
    QVector<ShortcutItem> shortcuts;
    QString nextCursor;
    bool hasMore = false;
    int activeCount = 0;
    int activeLimit = 500;
    bool hasActiveCount = false;
    bool hasActiveLimit = false;
};

struct ShortcutRange {
    int start = 0;
    int length = 0;
};

struct ShortcutHighlightSegment {
    QString text;
    bool match = false;
};

struct ShortcutTriggerNote {
    QString kind = QStringLiteral("none");
    QString message;
    QString duplicateId;
};

enum class ShortcutSaveOutcome {
    Saved,
    Duplicate,
    Limit,
    Gone,
    Failed,
};

ShortcutItem shortcutFromJson(const QJsonObject &object);
ShortcutPage shortcutPageFromJson(const QJsonObject &object);

QString normalizeShortcutText(const QString &value);
QString shortcutFold(const QString &value);
bool shortcutContains(const QString &text, const QString &query);
bool shortcutMatches(const ShortcutItem &shortcut, const QString &query);
QVector<ShortcutRange> shortcutMatchRanges(const QString &text, const QString &query);
QVector<ShortcutHighlightSegment> shortcutHighlightSegments(const QString &text, const QString &query);

QString shortcutPreview(const QString &text);
QString shortcutExcerpt(const QString &text, const QString &query);
QString shortcutRowPreview(const QString &text, const QString &query);
QString shortcutPrefix(const QString &value, int count);
QString shortcutShort(const QString &value, int limit = 40);

int shortcutScalarCount(const QString &value);
QString shortcutClamp(const QString &value, int limit);
QString shortcutTextCountLabel(int scalars);
QString shortcutMatchCountLabel(int count);

ShortcutTriggerNote shortcutTriggerNote(const QString &draftId, const QString &trigger,
                                        const QVector<ShortcutItem> &shortcuts);
bool shortcutCanSave(const QString &trigger, const QString &text, bool isNew, bool dirty,
                     bool canCreate, const ShortcutTriggerNote &note);

QString shortcutAtLimitCopy(int limit);
QString shortcutDeletedCopy(const QString &trigger);
QString shortcutDeleteFailedCopy(const QString &trigger);
QString shortcutGoneCopy();
QString shortcutLoadMoreFailedCopy();
QString shortcutNoMatchTitle(const QString &query);
QString shortcutNoMatchAdd(const QString &query);
QString shortcutSaveErrorMessage(int status, const QString &body, bool isNew, int limit,
                                 bool editGone = false);
ShortcutSaveOutcome shortcutSaveOutcome(int status, const QString &body, bool editGone = false);
bool shortcutListAttemptMatches(int mutationsAtFetch, int mutationsNow);
bool shortcutListAttemptsExhausted(int attempt);
bool shortcutLoadAllContinues(int pagesFetched, bool hasMore, bool failed);
bool shortcutRefreshNeedsTail(bool firstHasMore, int localCount, int firstCount);

QJsonObject shortcutCreateRequest(const QString &trigger, const QString &replacement,
                                  const QString &creationId, const QString &description = QString());
QJsonObject shortcutEditRequest(const ShortcutItem &base, const QString &trigger,
                                const QString &replacement, const QString &description = QString());

constexpr int kShortcutTriggerLimit = 120;
constexpr int kShortcutTextLimit = 16000;
constexpr int kShortcutTextCountFrom = 15000;
constexpr int kShortcutRowCharacters = 400;
constexpr int kShortcutPageSize = 50;
constexpr int kShortcutLoadAllPages = 20;
constexpr int kShortcutListRetryAttempts = 3;
constexpr int kShortcutRefreshTailPages = 40;
constexpr int kShortcutUndoWindowMs = 5000;

class ShortcutsModel {
public:
    void installFirstPage(const ShortcutPage &page);
    void mergeFirstPage(const ShortcutPage &page);
    bool appendPage(const ShortcutPage &page);
    bool reconcileRefresh(const ShortcutPage &first, const QVector<ShortcutPage> &tail, bool tailComplete);
    bool canLoadMore() const;
    QVector<ShortcutItem> visibleItems() const;
    QVector<ShortcutItem> allItems() const { return m_items; }
    const ShortcutItem *shortcut(const QString &id) const;
    bool canCreate() const { return m_activeCount < m_activeLimit; }
    bool atLimit() const { return !canCreate(); }
    int activeCount() const { return m_activeCount; }
    int activeLimit() const { return m_activeLimit; }
    void setCounts(int activeCount, int activeLimit);
    int mutationCount() const { return m_mutations; }
    void markMutated() { ++m_mutations; }
    const QString &nextCursor() const { return m_nextCursor; }
    bool hasMore() const { return m_hasMore; }
    const QString &selectedId() const { return m_selectedId; }
    void select(const QString &id) { m_selectedId = id; }
    const QString &query() const { return m_query; }
    void setQuery(const QString &query);
    bool isPendingDelete(const QString &id) const { return m_pendingDeletes.contains(id); }
    bool isWaitingDelete(const QString &id) const { return m_waiting.contains(id); }
    QStringList pendingDeleteIds() const { return m_pendingDeletes; }
    QStringList waitingDeleteIds() const;
    bool canUndo() const { return !m_waiting.isEmpty(); }
    bool deleteShortcut(const QString &id, bool moveSelection = true);
    bool undoDelete(const QString &id = QString());
    bool startDeleteCommit(const QString &id);
    ShortcutPage flushPendingDeletes();
    bool finishDelete(const QString &id, bool removedOnServer);
    bool isSaving() const { return m_saving; }
    void setSaving(bool saving, const QString &id = QString());
    QString savingId() const { return m_savingId; }
    void applyCreate(const ShortcutItem &item);
    bool applyEdit(const ShortcutItem &updated);
    bool removeShortcut(const QString &id);
    QString lastDeleteError;

private:
    void adjustSelectionAfterRemoval(const QString &id, const QStringList &visibleBefore);

    QVector<ShortcutItem> m_items;
    QString m_nextCursor;
    bool m_hasMore = false;
    int m_activeCount = 0;
    int m_activeLimit = 500;
    int m_mutations = 0;
    QString m_selectedId;
    QString m_query;
    QStringList m_pendingDeletes;
    QHash<QString, QString> m_waiting;
    bool m_saving = false;
    QString m_savingId;
};

} // namespace Kivi
