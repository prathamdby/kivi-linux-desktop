#pragma once

#include "core/types.h"
#include "ui/models/historysearch.h"
#include "ui/models/historytake.h"

#include <QDate>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

enum class HistoryWindow {
    AllTime,
    Today,
    Yesterday,
    Last7Days,
    Last30Days,
    Last90Days,
    Custom,
};

struct HistorySpan {
    QDate start;
    QDate end;
};

struct HistoryAppFacet {
    QString key;
    QString label;
    QString letterText;
    int count = 0;
    bool selected = false;
};

struct HistoryKindFacet {
    HistoryKind kind = HistoryKind::Dictation;
    Message title;
    int count = 0;
    bool selected = false;
};

// What the app and type menus offer, and what their pills say.
struct HistoryFacets {
    QVector<HistoryAppFacet> apps;
    QVector<HistoryKindFacet> kinds;
    Message appPill;
    Message typePill;
};

enum class HistoryEmptyKind { FirstRun, Search, Filters, Range, LoadFailed };

struct HistoryEmpty {
    HistoryEmptyKind kind = HistoryEmptyKind::FirstRun;
    Message title;
    Message subtitle;
    Message body;
    Message action;
    bool showsGlyph = false;
    bool showsClear = false;
    bool showsRetry = false;
};

// Which takes a window, the apps and the kinds keep. No app or no kind means all of them.
// Search words are HistorySearch. Day and range titles are dates.
class HistoryFilter {
public:
    HistoryFilter(QDate today, QStringList appKeys = {}, QVector<HistoryKind> kinds = {},
                  HistoryWindow window = HistoryWindow::AllTime, HistorySpan span = {});

    bool matches(const HistoryTake &take) const;
    // The takes this filter and the search keep, newest first.
    QVector<HistoryTake> apply(const QVector<HistoryTake> &takes,
                               const HistorySearch &search = HistorySearch(QString())) const;
    // Whether an app, a kind or a date narrows the list. Search words do not count.
    bool active() const;
    // Each menu counts the takes the other choices keep, whatever is searched.
    HistoryFacets facets(const QVector<HistoryTake> &takes) const;
    // Empty while nothing is searched or filtered.
    Message matchCount(int count, const QString &query) const;
    // What an empty list says. chord is the dictation key as shown to people.
    HistoryEmpty empty(const QString &query, bool loadFailed, const QString &chord = {}) const;

    static Message title(HistoryWindow window, HistorySpan span = {}, const QDate &today = {});
    static QVector<HistoryAppFacet> findApps(const QVector<HistoryAppFacet> &apps, const QString &query);

private:
    bool keepsDate(const HistoryTake &take) const;
    bool keepsApp(const HistoryTake &take) const;
    bool keepsKind(const HistoryTake &take) const;

    QDate m_today;
    QStringList m_appKeys;
    QVector<HistoryKind> m_kinds;
    HistoryWindow m_window = HistoryWindow::AllTime;
    HistorySpan m_span;
};

QVariantMap historyFacetsMap(const HistoryFacets &facets);
QVariantMap historyEmptyMap(const HistoryEmpty &empty);

} // namespace kivi::ui
