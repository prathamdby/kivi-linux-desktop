#include "ui/models/stylescard.h"

#include "core/style_names.h"
#include "ui/models/appnames.h"
#include "ui/models/stylevoices.h"
#include "ui/models/text.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <numeric>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

constexpr int kRowsToday = 5;
constexpr int kRowsUsual = 3;
constexpr int kAppsToday = 4;
constexpr int kAppsUsual = 3;
constexpr int kNamedSlots = 5;

struct Persona {
    QString displayName;
    bool isGlobal = false;
    int sortIndex = 0;
    QString activeCard;
};

struct App {
    QString bundleId;
    QString name;
    QString personaSlug;
    QString placement;
    qint64 useCount = 0;
    std::optional<QString> card; // set for this app alone
};

struct Snapshot {
    QHash<QString, Persona> personas;
    QVector<App> apps;
};

struct Group {
    Message title;
    int slot = 0;
    QHash<QString, int> uses; // by app
};

using Groups = QVector<Group>;

Message message(const char *source, const QStringList &args = {}) {
    return {source, args, {}};
}

Snapshot read(const QJsonObject &json) {
    Snapshot snapshot;
    for (const QJsonValue &value : json.value(u"personas"_s).toArray()) {
        const QJsonObject persona = value.toObject();
        const QString slug = Kivi::normalizeStylePersonaSlug(persona.value(u"slug"_s).toString());
        if (!snapshot.personas.contains(slug))
            snapshot.personas.insert(slug, {persona.value(u"display_name"_s).toString(),
                                            StyleVoices::isGlobal(persona),
                                            persona.value(u"sort_index"_s).toInt(),
                                            persona.value(u"active_card"_s).toString()});
    }
    for (const QJsonValue &value : json.value(u"apps"_s).toArray()) {
        const QJsonObject app = value.toObject();
        const QJsonValue card = app.value(u"override"_s).toObject().value(u"card"_s);
        snapshot.apps.append({app.value(u"bundle_id"_s).toString(), app.value(u"name"_s).toString(),
                              Kivi::normalizeStylePersonaSlug(app.value(u"persona_slug"_s).toString()),
                              app.value(u"placement"_s).toString(), app.value(u"use_count"_s).toInteger(),
                              card.isString() ? std::optional(card.toString()) : std::nullopt});
    }
    return snapshot;
}

const Persona *personaOf(const Snapshot &snapshot, const QString &slug) {
    const auto found = snapshot.personas.constFind(slug);
    return found == snapshot.personas.cend() ? nullptr : &*found;
}

// A persona's voice, or nothing when its name is none of Kivi's own.
std::optional<StyleVoice> voiceOf(const Persona *persona, const QString &slug) {
    if (persona ? persona->isGlobal : slug == "global"_L1)
        return StyleVoice::Other;
    if (!persona)
        return std::nullopt;
    const QString name = persona->displayName.trimmed().toLower();
    if (name == "other apps"_L1 || name == "writing"_L1 || name == "productivity"_L1)
        return StyleVoice::Other;
    const StyleVoice voice = StyleVoices::fromName(name);
    return voice == StyleVoice::Other ? std::nullopt : std::optional(voice);
}

// The colour a style keeps: the named voices first, then the person's own in their order.
int slotOf(std::optional<StyleVoice> voice, const Persona *persona) {
    if (!voice)
        return kNamedSlots + (persona ? persona->sortIndex : 0);
    switch (*voice) {
    case StyleVoice::Work:
        return 0;
    case StyleVoice::Email:
        return 1;
    case StyleVoice::Personal:
        return 2;
    case StyleVoice::Other:
        return 3;
    case StyleVoice::Developer:
        return 4;
    }
    return 3;
}

// What a voice's card sounds like.
Message toneTitle(StyleVoice voice, const QString &card) {
    static constexpr const char *kTitles[][3] = {
        {QT_TRANSLATE_NOOP("Kivi", "Natural"), QT_TRANSLATE_NOOP("Kivi", "Very casual"),
         QT_TRANSLATE_NOOP("Kivi", "Polished")},
        {QT_TRANSLATE_NOOP("Kivi", "Clear"), QT_TRANSLATE_NOOP("Kivi", "Casual"),
         QT_TRANSLATE_NOOP("Kivi", "Formal")},
        {QT_TRANSLATE_NOOP("Kivi", "Professional"), QT_TRANSLATE_NOOP("Kivi", "Friendly"),
         QT_TRANSLATE_NOOP("Kivi", "Formal")},
        {QT_TRANSLATE_NOOP("Kivi", "Clear"), QT_TRANSLATE_NOOP("Kivi", "Concise"),
         QT_TRANSLATE_NOOP("Kivi", "Structured")},
        {QT_TRANSLATE_NOOP("Kivi", "Balanced"), QT_TRANSLATE_NOOP("Kivi", "Minimal"),
         QT_TRANSLATE_NOOP("Kivi", "Polished")},
    };
    const QString id = Kivi::normalizeStyleCard(card);
    const int column = id == "custom"_L1 ? 1 : id == "formal"_L1 ? 2 : 0;
    return message(kTitles[int(voice)][column]);
}

void add(Groups &groups, const Message &title, int slot, const QString &app, int uses) {
    auto group = std::find_if(groups.begin(), groups.end(), [&title](const Group &item) {
        return item.title.english() == title.english();
    });
    if (group == groups.end())
        group = groups.insert(groups.end(), {title, slot, {}});
    group->slot = qMin(group->slot, slot);
    group->uses[app] += uses;
}

// Today's takes, by the style each was written in.
Groups spoken(const Snapshot &snapshot, const QVector<StyleTakeMark> &marks) {
    Groups groups;
    for (const StyleTakeMark &mark : marks) {
        const QString slug = Kivi::normalizeStylePersonaSlug(mark.personaSlug);
        const Persona *persona = personaOf(snapshot, slug);
        const std::optional<StyleVoice> voice = voiceOf(persona, slug);
        const Message title = voice || !persona ? StyleVoices::copy(voice.value_or(StyleVoice::Other)).title
                                                : Message::text(persona->displayName);
        add(groups, title, slotOf(voice, persona), mark.appKey, 1);
    }
    return groups;
}

// The tone each used app is set to.
Groups usual(const Snapshot &snapshot) {
    Groups groups;
    for (const App &app : snapshot.apps) {
        if (app.placement != "assigned"_L1 && app.useCount <= 0)
            continue;
        const Persona *persona = personaOf(snapshot, app.personaSlug);
        const StyleVoice voice = voiceOf(persona, app.personaSlug).value_or(StyleVoice::Other);
        const QString card = app.card.value_or(persona ? persona->activeCard : QString());
        add(groups, toneTitle(voice, card), slotOf(voice, persona), app.bundleId,
            int(qMax(qint64(1), app.useCount)));
    }
    return groups;
}

int total(const Group &group) {
    return std::accumulate(group.uses.cbegin(), group.uses.cend(), 0);
}

QVector<StylesCardApp> appsByUse(const QHash<QString, int> &uses, const QVector<App> &apps) {
    QStringList ids = uses.keys();
    ids.removeAll(QString());
    std::sort(ids.begin(), ids.end(), [&uses](const QString &a, const QString &b) {
        return uses.value(a) != uses.value(b) ? uses.value(a) > uses.value(b) : a < b;
    });
    QVector<StylesCardApp> found;
    for (const QString &id : ids) {
        const auto app = std::find_if(apps.cbegin(), apps.cend(), [&id](const App &item) {
            return item.bundleId.compare(id, Qt::CaseInsensitive) == 0;
        });
        found.append({id, appName({app == apps.cend() ? QString() : app->name, {}, id})});
    }
    return found;
}

// Whole percents that add up to 100: what rounding down leaves goes to the largest remainders.
void share(QVector<StylesCardRow> &rows) {
    int takes = 0;
    for (const StylesCardRow &row : rows)
        takes += row.takes;
    if (takes == 0)
        return;
    int left = 100;
    QVector<int> order(rows.size());
    std::iota(order.begin(), order.end(), 0);
    for (StylesCardRow &row : rows) {
        row.percent = row.takes * 100 / takes;
        left -= row.percent;
    }
    std::stable_sort(order.begin(), order.end(), [&rows, takes](int a, int b) {
        return rows.at(a).takes * 100 % takes > rows.at(b).takes * 100 % takes;
    });
    for (int index = 0; index < left; ++index)
        ++rows[order.at(index)].percent;
}

QVector<StylesCardRow> rowsOf(Groups groups, const QVector<App> &apps, bool today) {
    std::sort(groups.begin(), groups.end(), [today](const Group &a, const Group &b) {
        if (today && total(a) != total(b))
            return total(a) > total(b);
        if (a.slot != b.slot)
            return a.slot < b.slot;
        return a.title.english() < b.title.english();
    });
    QVector<StylesCardRow> rows;
    for (const Group &group : groups)
        rows.append({group.title.english(), group.title, group.slot, appsByUse(group.uses, apps),
                     today ? total(group) : 0, 0});
    share(rows);
    return rows;
}

// "Clear in Slack, professional in Outlook", from the first two styles.
Message soundLine(const QVector<StylesCardRow> &rows) {
    QVector<Message> parts;
    for (qsizetype index = 0; index < qMin(qsizetype(2), rows.size()); ++index) {
        const StylesCardRow &row = rows.at(index);
        if (row.apps.isEmpty())
            continue;
        const QString title = index == 0 ? shown(row.title) : shown(row.title).toLower();
        parts.append(message(QT_TRANSLATE_NOOP("Kivi", "%1 in %2"), {title, row.apps.first().name}));
    }
    if (parts.isEmpty())
        return message(QT_TRANSLATE_NOOP("Kivi", "Kivi matches each app’s tone"));
    if (parts.size() == 1)
        return parts.first();
    return Message::text(shown(parts.at(0)) + u", "_s + shown(parts.at(1)));
}

void showToday(StylesCardCopy &card) {
    const qsizetype styles = card.rows.size();
    card.label = message(QT_TRANSLATE_NOOP("Kivi", "Styles. %1 today"),
                         {counted(styles, QT_TRANSLATE_NOOP("Kivi", "style"), QT_TRANSLATE_NOOP("Kivi", "styles"))});
    card.headline = Message::text(grouped(styles));
    card.unit = message(styles == 1 ? QT_TRANSLATE_NOOP("Kivi", "style today")
                                    : QT_TRANSLATE_NOOP("Kivi", "styles today"));
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Kivi matched each app’s tone"));
}

void showUsual(StylesCardCopy &card) {
    card.label = message(QT_TRANSLATE_NOOP("Kivi", "Styles. Sound like you"));
    card.headline = message(QT_TRANSLATE_NOOP("Kivi", "Sound like you"));
    card.foot = message(QT_TRANSLATE_NOOP("Kivi", "Choose styles"));
    if (!card.rows.isEmpty()) {
        card.line = soundLine(card.rows);
        return;
    }
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Same words, the right tone for each app"));
    card.examples = {{u"slack"_s, u"Slack"_s, message(QT_TRANSLATE_NOOP("Kivi", "running 5 min late"))},
                     {u"outlook"_s, u"Outlook"_s,
                      message(QT_TRANSLATE_NOOP("Kivi", "Hi Ravi, running five minutes late."))}};
}

QVariantMap legendMap(const StylesCardRow &row, bool today) {
    QVariantList apps;
    for (const StylesCardApp &app : row.apps.mid(0, today ? kAppsToday : kAppsUsual))
        apps.append(QVariantMap{{u"id"_s, app.id}, {u"name"_s, app.name}});
    QVariantMap map{{u"id"_s, row.id},
                    {u"title"_s, shown(row.title)},
                    {u"slot"_s, row.slot},
                    {u"apps"_s, apps},
                    {u"accessibleName"_s, shown(row.title)}};
    if (today) {
        const QString percent = u"%1%"_s.arg(row.percent);
        map.insert(u"percent"_s, row.percent);
        map.insert(u"percentLabel"_s, percent);
        map.insert(u"accessibleName"_s, shown(row.title) + u", "_s + percent);
    }
    return map;
}

QVariantMap segmentMap(const StylesCardRow &row) {
    const QString takes =
        counted(row.takes, QT_TRANSLATE_NOOP("Kivi", "take"), QT_TRANSLATE_NOOP("Kivi", "takes"));
    return {{u"id"_s, row.id},
            {u"title"_s, shown(row.title)},
            {u"slot"_s, row.slot},
            {u"takes"_s, row.takes},
            {u"tip"_s, shown(row.title) + u": "_s + takes}};
}

QVariantList exampleMaps(const QVector<StylesExample> &examples) {
    QVariantList maps;
    for (const StylesExample &example : examples)
        maps.append(QVariantMap{{u"appId"_s, example.appId},
                                {u"app"_s, example.app},
                                {u"text"_s, shown(example.text)},
                                {u"accessibleName"_s, example.app + u": "_s + shown(example.text)}});
    return maps;
}

} // namespace

QVector<StyleTakeMark> StylesCard::today(const QVector<StyleTakeMark> &marks, const QVector<RecentFinished> &takes,
                                         const QDateTime &nowLocal) {
    QSet<QString> present;
    for (const RecentFinished &take : takes) {
        if (sameDay(take.atUtc, nowLocal))
            present.insert(take.id);
    }
    QVector<StyleTakeMark> found = marks;
    found.removeIf([&present](const StyleTakeMark &mark) { return !present.contains(mark.takeId); });
    return found;
}

StylesCardCopy StylesCard::copy(const QJsonObject &snapshot, const QVector<StyleTakeMark> &tracked) {
    StylesCardCopy card;
    card.loaded = snapshot.contains(u"personas"_s) || snapshot.contains(u"apps"_s);
    card.spokeToday = card.loaded && !tracked.isEmpty();
    const Snapshot styles = read(snapshot);
    card.rows = rowsOf(card.spokeToday ? spoken(styles, tracked) : usual(styles), styles.apps, card.spokeToday);
    if (card.spokeToday)
        showToday(card);
    else
        showUsual(card);
    return card;
}

QVariantMap stylesCardMap(const StylesCardCopy &card) {
    QVariantList legend;
    for (const StylesCardRow &row : card.rows.mid(0, card.spokeToday ? kRowsToday : kRowsUsual))
        legend.append(legendMap(row, card.spokeToday));
    QVariantList bar;
    QStringList shares;
    if (card.spokeToday) {
        for (const StylesCardRow &row : card.rows) {
            bar.append(segmentMap(row));
            shares.append(u"%1 %2%"_s.arg(shown(row.title)).arg(row.percent));
        }
    }
    return {{u"loaded"_s, card.loaded},
            {u"spokeToday"_s, card.spokeToday},
            {u"label"_s, shown(card.label)},
            {u"headline"_s, shown(card.headline)},
            {u"unit"_s, shown(card.unit)},
            {u"line"_s, shown(card.line)},
            {u"foot"_s, shown(card.foot)},
            {u"legend"_s, legend},
            {u"bar"_s, bar},
            {u"barName"_s, shares.join(u", "_s)},
            {u"examples"_s, exampleMaps(card.examples)}};
}

} // namespace kivi::ui
