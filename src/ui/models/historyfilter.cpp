#include "ui/models/historyfilter.h"

#include "ui/models/dates.h"
#include "ui/models/historyrows.h"
#include "ui/models/text.h"

#include <QMap>
#include <QTimeZone>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

QDateTime dayStart(const QDate &date) {
    return QDateTime(date, QTime(0, 0), QTimeZone(QTimeZone::LocalTime));
}

HistorySpan ordered(HistorySpan span) {
    if (span.start.isValid() && span.end.isValid() && span.start > span.end)
        std::swap(span.start, span.end);
    return span;
}

bool complete(const HistorySpan &span) {
    return span.start.isValid() && span.end.isValid();
}

// The first and last day a window keeps. Invalid when it keeps every day.
HistorySpan daysOf(HistoryWindow window, const HistorySpan &span, const QDate &today) {
    switch (window) {
    case HistoryWindow::Today:
        return {today, today};
    case HistoryWindow::Yesterday:
        return {today.addDays(-1), today.addDays(-1)};
    case HistoryWindow::Last7Days:
        return {today.addDays(-6), today};
    case HistoryWindow::Last30Days:
        return {today.addDays(-29), today};
    case HistoryWindow::Last90Days:
        return {today.addDays(-89), today};
    case HistoryWindow::Custom:
        return complete(span) ? span : HistorySpan{};
    case HistoryWindow::AllTime:
        break;
    }
    return {};
}

// Takes of one app, however its id is cased.
QString groupOf(const QString &appKey) {
    return appKey.toCaseFolded();
}

HistoryAppFacet appFacet(const HistoryTake &take) {
    HistoryAppFacet app;
    app.key = take.appKey;
    app.label = take.appKey.isEmpty() ? shown(Message{QT_TRANSLATE_NOOP("Kivi", "Unknown app"), {}, {}})
                                      : appLabel(take);
    app.letterText = shortened(app.label, 1).toUpper();
    return app;
}

// One entry per app, most takes first. A chosen app stays listed with no takes.
QVector<HistoryAppFacet> appFacets(const QVector<HistoryTake> &takes, const QStringList &selected) {
    QMap<QString, HistoryAppFacet> apps;
    QMap<QString, QString> savedNames;
    for (const HistoryTake &take : takes) {
        const QString group = groupOf(take.appKey);
        // The greatest saved name labels the app, so the order of the takes does not matter.
        const bool better = !apps.contains(group) || take.appName > savedNames.value(group);
        HistoryAppFacet &app = apps[group];
        const int count = app.count;
        if (better) {
            app = appFacet(take);
            savedNames.insert(group, take.appName);
        }
        app.count = count + 1;
    }
    for (const QString &key : selected) {
        const QString group = groupOf(key);
        if (!apps.contains(group)) {
            HistoryTake none;
            none.appKey = key;
            apps.insert(group, appFacet(none));
        }
        apps[group].selected = true;
    }

    QVector<HistoryAppFacet> list = apps.values();
    std::sort(list.begin(), list.end(), [](const HistoryAppFacet &left, const HistoryAppFacet &right) {
        if (left.count != right.count)
            return left.count > right.count;
        return QString::localeAwareCompare(left.label.toCaseFolded(), right.label.toCaseFolded()) < 0;
    });
    return list;
}

Message appPill(const QVector<HistoryAppFacet> &apps, const QStringList &selected) {
    if (selected.isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "All apps"), {}, {}};
    if (selected.size() > 1)
        return {QT_TRANSLATE_NOOP("Kivi", "%1 apps"), {QString::number(selected.size())}, {}};
    for (const HistoryAppFacet &app : apps) {
        if (app.selected)
            return Message::text(app.label);
    }
    return {};
}

Message typePill(const QVector<HistoryKind> &selected) {
    if (selected.isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "All types"), {}, {}};
    if (selected.size() > 1)
        return {QT_TRANSLATE_NOOP("Kivi", "%1 types"), {QString::number(selected.size())}, {}};
    return HistoryRows::kindTitle(selected.constFirst());
}

} // namespace

HistoryFilter::HistoryFilter(QDate today, QStringList appKeys, QVector<HistoryKind> kinds, HistoryWindow window,
                             HistorySpan span)
    : m_today(today.isValid() ? today : QDate::currentDate()), m_appKeys(std::move(appKeys)),
      m_kinds(std::move(kinds)), m_window(window), m_span(ordered(span)) {}

bool HistoryFilter::keepsDate(const HistoryTake &take) const {
    const HistorySpan days = daysOf(m_window, m_span, m_today);
    if (!complete(days))
        return true;
    return take.createdAt >= dayStart(days.start) && take.createdAt < dayStart(days.end.addDays(1));
}

bool HistoryFilter::keepsApp(const HistoryTake &take) const {
    return m_appKeys.isEmpty() || m_appKeys.contains(take.appKey, Qt::CaseInsensitive);
}

bool HistoryFilter::keepsKind(const HistoryTake &take) const {
    return m_kinds.isEmpty() || m_kinds.contains(take.kind);
}

bool HistoryFilter::matches(const HistoryTake &take) const {
    return keepsDate(take) && keepsApp(take) && keepsKind(take);
}

QVector<HistoryTake> HistoryFilter::apply(const QVector<HistoryTake> &takes, const HistorySearch &search) const {
    QVector<HistoryTake> kept;
    for (const HistoryTake &take : takes) {
        if (matches(take) && search.matches(take))
            kept.append(take);
    }
    std::sort(kept.begin(), kept.end(), [](const HistoryTake &left, const HistoryTake &right) {
        if (left.createdAt != right.createdAt)
            return left.createdAt > right.createdAt;
        return left.id > right.id;
    });
    return kept;
}

bool HistoryFilter::active() const {
    return !m_appKeys.isEmpty() || !m_kinds.isEmpty() || complete(daysOf(m_window, m_span, m_today));
}

HistoryFacets HistoryFilter::facets(const QVector<HistoryTake> &takes) const {
    QVector<HistoryTake> ofChosenKinds;
    QMap<HistoryKind, int> counts;
    for (const HistoryTake &take : takes) {
        if (!keepsDate(take))
            continue;
        if (keepsApp(take))
            ++counts[take.kind];
        if (keepsKind(take))
            ofChosenKinds.append(take);
    }

    HistoryFacets facets;
    facets.apps = appFacets(ofChosenKinds, m_appKeys);
    for (const HistoryKind kind : {HistoryKind::Dictation, HistoryKind::Edit, HistoryKind::HeyKivi})
        facets.kinds.append({kind, HistoryRows::kindTitle(kind), counts.value(kind), m_kinds.contains(kind)});
    facets.appPill = appPill(facets.apps, m_appKeys);
    facets.typePill = typePill(m_kinds);
    return facets;
}

Message HistoryFilter::matchCount(int count, const QString &query) const {
    if (!active() && query.trimmed().isEmpty())
        return {};
    const char *source = count == 1 ? QT_TRANSLATE_NOOP("Kivi", "%1 take") : QT_TRANSLATE_NOOP("Kivi", "%1 takes");
    return {source, {QString::number(count)}, {}};
}

HistoryEmpty HistoryFilter::empty(const QString &query, bool loadFailed, const QString &chord) const {
    HistoryEmpty state;
    const QString words = query.trimmed();
    const bool narrowedByChoice = !m_appKeys.isEmpty() || !m_kinds.isEmpty();
    if (loadFailed) {
        state.kind = HistoryEmptyKind::LoadFailed;
        state.title = {QT_TRANSLATE_NOOP("Kivi", "Couldn\u2019t load History"), {}, {}};
        state.showsRetry = true;
        return state;
    }
    if (!words.isEmpty()) {
        state.kind = HistoryEmptyKind::Search;
        state.title = {QT_TRANSLATE_NOOP("Kivi", "No takes match \u201c%1\u201d"), {words}, {}};
        state.subtitle = {QT_TRANSLATE_NOOP("Kivi", "Try fewer words, or clear the filters."), {}, {}};
        state.showsClear = active();
    } else if (narrowedByChoice) {
        state.kind = HistoryEmptyKind::Filters;
        state.title = {QT_TRANSLATE_NOOP("Kivi", "No takes match these filters"), {}, {}};
        state.showsClear = true;
    } else if (active()) {
        state.kind = HistoryEmptyKind::Range;
        state.title = {QT_TRANSLATE_NOOP("Kivi", "No takes in this range"), {}, {}};
        state.showsClear = true;
    } else {
        const QString key = chord.isEmpty() ? shown(Message{QT_TRANSLATE_NOOP("Kivi", "your Kivi key"), {}, {}}) : chord;
        state.title = {QT_TRANSLATE_NOOP("Kivi", "Your takes land here"), {}, {}};
        state.body = {QT_TRANSLATE_NOOP("Kivi", "Hold %1 and talk in any app. Every take is saved here, ready to "
                                                "search, copy or fix."),
                      {key},
                      {}};
        state.action = {QT_TRANSLATE_NOOP("Kivi", "Try your first take"), {}, {}};
        return state;
    }
    state.showsGlyph = true;
    return state;
}

Message HistoryFilter::title(HistoryWindow window, HistorySpan span, const QDate &today) {
    switch (window) {
    case HistoryWindow::Today:
        return {QT_TRANSLATE_NOOP("Kivi", "Today"), {}, {}};
    case HistoryWindow::Yesterday:
        return {QT_TRANSLATE_NOOP("Kivi", "Yesterday"), {}, {}};
    case HistoryWindow::Last7Days:
        return {QT_TRANSLATE_NOOP("Kivi", "Last 7 days"), {}, {}};
    case HistoryWindow::Last30Days:
        return {QT_TRANSLATE_NOOP("Kivi", "Last 30 days"), {}, {}};
    case HistoryWindow::Last90Days:
        return {QT_TRANSLATE_NOOP("Kivi", "Last 90 days"), {}, {}};
    case HistoryWindow::Custom:
        if (complete(span)) {
            const HistorySpan days = ordered(span);
            return Message::text(rangeTitle(days.start, days.end, today.isValid() ? today : QDate::currentDate()));
        }
        break;
    case HistoryWindow::AllTime:
        break;
    }
    return {QT_TRANSLATE_NOOP("Kivi", "Any time"), {}, {}};
}

QVector<HistoryAppFacet> HistoryFilter::findApps(const QVector<HistoryAppFacet> &apps, const QString &query) {
    const QString wanted = query.trimmed();
    QVector<HistoryAppFacet> found;
    for (const HistoryAppFacet &app : apps) {
        if (app.label.contains(wanted, Qt::CaseInsensitive))
            found.append(app);
    }
    return found;
}

QVariantMap historyFacetsMap(const HistoryFacets &facets) {
    QVariantList apps;
    for (const HistoryAppFacet &app : facets.apps) {
        apps.append(QVariantMap{{u"key"_s, app.key},
                                {u"label"_s, app.label},
                                {u"letterText"_s, app.letterText},
                                {u"count"_s, app.count},
                                {u"selected"_s, app.selected}});
    }
    QVariantList kinds;
    for (const HistoryKindFacet &kind : facets.kinds) {
        kinds.append(QVariantMap{{u"kind"_s, static_cast<int>(kind.kind)},
                                 {u"title"_s, shown(kind.title)},
                                 {u"count"_s, kind.count},
                                 {u"selected"_s, kind.selected}});
    }
    return {{u"apps"_s, apps},
            {u"kinds"_s, kinds},
            {u"appPill"_s, shown(facets.appPill)},
            {u"typePill"_s, shown(facets.typePill)}};
}

QVariantMap historyEmptyMap(const HistoryEmpty &empty) {
    return {{u"kind"_s, static_cast<int>(empty.kind)},
            {u"title"_s, shown(empty.title)},
            {u"subtitle"_s, shown(empty.subtitle)},
            {u"body"_s, shown(empty.body)},
            {u"action"_s, shown(empty.action)},
            {u"showsGlyph"_s, empty.showsGlyph},
            {u"showsClear"_s, empty.showsClear},
            {u"showsRetry"_s, empty.showsRetry}};
}

} // namespace kivi::ui
