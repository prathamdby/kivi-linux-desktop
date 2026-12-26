#include "ui/models/styleapplist.h"

#include "core/style_names.h"
#include "ui/models/text.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <tuple>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

using Installed = QList<kivi::desktop::StyleInstalledApp>;
using kivi::desktop::styleAppKey;

// Which of two records of one app speaks for it.
auto rank(const StyleAppRecord &app, const Installed &installed) {
    const auto *found = styleInstalledFor(installed, app.id);
    const bool exact = found && found->id == app.id.trimmed().toLower();
    return std::make_tuple(exact, app.lastSeen.isValid() ? app.lastSeen.toMSecsSinceEpoch() : 0,
                           app.placement != StylePlacement::Suggested, app.useCount);
}

// An app taken back out of every style, never used since, leaves the list.
bool released(const StyleAppRecord &app, const StylePins &pins) {
    return app.slug == u"global"_s && app.placement == StylePlacement::Assigned && app.useCount == 0 && !app.ownStyle
           && !pins.pinned(app.id);
}

QVector<StyleAppRecord> oneEach(const StyleAppRecords &records, const Installed &installed, const StylePins &pins) {
    QVector<StyleAppRecord> apps;
    QHash<QString, qsizetype> byKey;
    for (const StyleAppRecord &app : records.all()) {
        const QString key = styleAppKey(app.id);
        const auto found = byKey.constFind(key);
        if (found == byKey.constEnd()) {
            byKey.insert(key, apps.size());
            apps.append(app);
            continue;
        }
        StyleAppRecord &kept = apps[found.value()];
        const qint64 total = kept.useCount + app.useCount;
        if (rank(app, installed) > rank(kept, installed))
            kept = app;
        kept.useCount = total;
    }
    apps.removeIf([&pins](const StyleAppRecord &app) { return released(app, pins); });
    return apps;
}

StyleAppRow rowFor(const QString &id, const QString &name, const Installed &installed) {
    StyleAppRow row;
    row.id = id;
    row.name = name;
    if (const auto *found = styleInstalledFor(installed, id))
        row.icon = found->icon;
    return row;
}

void setStyle(StyleAppRow &row, const StyleAppRecords &records, const StyleAppRecord &app) {
    row.voice = records.voiceOf(app.slug);
    row.tone = styleToneOfCard(app.card.isEmpty() ? records.cardOf(app.slug) : app.card);
    row.toneName = StyleVoices::tones(row.voice).at(int(row.tone)).name;
}

QVector<StyleAppRow> addedRows(const StyleAppRecords &records, const QVector<StyleAppRecord> &apps,
                               const Installed &installed, const QString &slug) {
    const QString global = records.globalSlug();
    const bool removable = records.voiceOf(slug) != StyleVoice::Other && !global.isEmpty();
    QVector<std::pair<qint64, StyleAppRow>> used;
    for (const StyleAppRecord &app : apps) {
        if (app.slug != slug)
            continue;
        StyleAppRow row = rowFor(app.id, styleAppDisplayName(app, installed), installed);
        setStyle(row, records, app);
        row.added = true;
        row.caption = records.ownNote(app);
        if (removable)
            row.action = {QT_TRANSLATE_NOOP("Kivi", "Remove")};
        used.append({app.useCount, row});
    }
    std::stable_sort(used.begin(), used.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first)
            return a.first > b.first;
        return a.second.name.compare(b.second.name, Qt::CaseInsensitive) < 0;
    });
    QVector<StyleAppRow> rows;
    for (const auto &entry : used)
        rows.append(entry.second);
    return rows;
}

// A row outside the style: what adding it would do.
StyleAppRow offer(const StyleAppRecords &records, const QString &id, const QString &name, const Installed &installed,
                  const StyleAppRecord *record) {
    StyleAppRow row = rowFor(id, name, installed);
    if (record)
        setStyle(row, records, *record);
    else
        row.toneName = StyleVoices::tones(row.voice).at(int(row.tone)).name;
    row.move = record && record->placement != StylePlacement::Suggested && record->slug != u"global"_s
               && record->slug != records.globalSlug() && records.hasPersona(record->slug);
    if (row.move)
        row.caption = styleInVoice(styleVoiceTitle(row.voice));
    row.action = {row.move ? QT_TRANSLATE_NOOP("Kivi", "Move here") : QT_TRANSLATE_NOOP("Kivi", "Add")};
    return row;
}

// Installed apps first claim a key; apps only the server knows follow.
QVector<StyleAppRow> otherRows(const StyleAppRecords &records, const QVector<StyleAppRecord> &apps,
                               const Installed &installed, QSet<QString> taken) {
    QHash<QString, const StyleAppRecord *> byKey;
    for (const StyleAppRecord &app : apps)
        byKey.insert(styleAppKey(app.id), &app);
    QVector<StyleAppRow> rows;
    for (const kivi::desktop::StyleInstalledApp &app : installed) {
        const QString key = styleAppKey(app.id);
        if (key.isEmpty() || taken.contains(key))
            continue;
        taken.insert(key);
        const StyleAppRecord *record = byKey.value(key);
        const bool same = record && record->id.compare(app.id, Qt::CaseInsensitive) == 0;
        rows.append(offer(records, same ? record->id : app.id.toLower(), app.name, installed, record));
    }
    for (const StyleAppRecord &app : apps) {
        const QString key = styleAppKey(app.id);
        if (taken.contains(key))
            continue;
        taken.insert(key);
        rows.append(offer(records, app.id, styleAppDisplayName(app, installed), installed, &app));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const StyleAppRow &a, const StyleAppRow &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return rows;
}

QString openTip(const StyleAppRow &row) {
    QString note = shown(row.caption);
    if (note.isEmpty())
        return shown({QT_TRANSLATE_NOOP("Kivi", "Open %1"), {row.name}});
    note[0] = note.at(0).toLower();
    return shown({QT_TRANSLATE_NOOP("Kivi", "Open %1 · %2"), {row.name, note}});
}

QVariantMap voiceMap(StyleVoice voice, const QVector<StyleToneCopy> &tones = {}) {
    return styleVoiceMap(StyleVoices::copy(voice), tones);
}

QVariantList toneMaps() {
    return voiceMap(StyleVoice::Other, StyleVoices::tones(StyleVoice::Other)).value(u"tones"_s).toList();
}

} // namespace

QVector<StyleAppRow> StyleAppList::rows(const StyleAppRecords &records, const Installed &installed,
                                        const StylePins &pins, const QString &slug) {
    const QVector<StyleAppRecord> apps = oneEach(records, installed, pins);
    QVector<StyleAppRow> rows = addedRows(records, apps, installed, slug);
    QSet<QString> taken;
    for (const StyleAppRow &row : std::as_const(rows))
        taken.insert(styleAppKey(row.id));
    rows.append(otherRows(records, apps, installed, taken));
    return rows;
}

StyleAppSplit StyleAppList::split(StyleVoice voice, const QVector<StyleAppRow> &apps, const QString &query) {
    const QString needle = query.trimmed();
    StyleAppSplit split;
    for (const StyleAppRow &app : apps) {
        if (!needle.isEmpty() && !app.name.contains(needle, Qt::CaseInsensitive))
            continue;
        if (app.added && app.voice == voice)
            split.added.append(app);
        else
            split.other.append(app);
    }
    return split;
}

QVariantMap styleAppRowMap(const StyleAppRow &row) {
    const QString caption = shown(row.caption);
    const QString action = shown(row.action);
    QVariantMap map{{u"id"_s, row.id},
                    {u"name"_s, row.name},
                    {u"icon"_s, row.icon},
                    {u"added"_s, row.added},
                    {u"voice"_s, styleVoiceKey(row.voice)},
                    {u"tone"_s, styleToneKey(row.tone)},
                    {u"toneName"_s, shown(row.toneName)},
                    {u"caption"_s, caption},
                    {u"action"_s, action},
                    {u"actionName"_s, action.isEmpty() ? QString() : action + u' ' + row.name},
                    {u"accessibleName"_s, caption.isEmpty() ? row.name : row.name + u", "_s + caption}};
    if (row.added) {
        map.insert(u"tip"_s, openTip(row));
        if (!action.isEmpty())
            map.insert(u"help"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Press Delete to remove %1"), {row.name}}));
    }
    return map;
}

QString styleVoiceKey(StyleVoice voice) {
    return voiceMap(voice).value(u"voice"_s).toString();
}

QString styleVoiceTitle(StyleVoice voice) {
    return shown(StyleVoices::copy(voice).title);
}

QString styleVoiceInSentence(StyleVoice voice) {
    return styleVoiceTitle(voice).toLower();
}

Message styleInVoice(const QString &voiceName) {
    return {QT_TRANSLATE_NOOP("Kivi", "In %1"), {voiceName}};
}

QString styleBackName(StyleVoice voice) {
    return shown({QT_TRANSLATE_NOOP("Kivi", "Back to %1"), {styleVoiceTitle(voice)}});
}

StyleTone styleToneOfCard(const QString &card) {
    const QString value = Kivi::normalizeStyleCard(card);
    if (value == u"custom"_s)
        return StyleTone::Casual;
    return value == u"formal"_s ? StyleTone::Formal : StyleTone::Balanced;
}

QString styleToneKey(StyleTone tone) {
    return toneMaps().at(int(tone)).toMap().value(u"tone"_s).toString();
}

QString styleCardForTone(const QString &tone) {
    for (const QVariant &entry : toneMaps()) {
        const QVariantMap map = entry.toMap();
        const QString card = map.value(u"card"_s).toString();
        if (tone == map.value(u"tone"_s).toString() || tone == card)
            return card;
    }
    return {};
}

} // namespace kivi::ui
