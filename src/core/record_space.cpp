#include "core/record_space.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>
#include <QTimeZone>

#include <algorithm>
#include <cmath>

namespace Kivi {

namespace {

QDateTime utcOf(const QDateTime &value) {
    return value.isValid() ? value.toUTC() : value;
}

QString sentence(QString text) {
    if (!text.isEmpty())
        text[0] = text[0].toUpper();
    return text;
}

QString collapse(const QString &text) {
    return RecordCopy::collapseWhitespace(text);
}

QString firstLetter(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("·");
    const QList<uint> ucs = trimmed.toUcs4();
    if (ucs.isEmpty())
        return QStringLiteral("·");
    return QString::fromUcs4(&ucs.constFirst(), 1).toUpper();
}

struct StyleEntry {
    QString style;
    int slot = 0;
    QMap<QString, int> apps;
    int insertion = 0;
};

QString voiceTitleFromPersona(const RecordStylesSnapshot &snapshot, const RecordStylesPersona *persona) {
    if (!persona)
        return QStringLiteral("Other apps");
    const QString canonical = RecordSpaceBuilder::canonicalPersonaName(persona->displayName, persona->isGlobal);
    if (canonical == QLatin1String("Personal Messaging"))
        return QStringLiteral("Personal messaging");
    if (canonical == QLatin1String("Work Messaging"))
        return QStringLiteral("Work messaging");
    if (canonical == QLatin1String("Email"))
        return QStringLiteral("Email");
    if (canonical == QLatin1String("Developer"))
        return QStringLiteral("Developer");
    return QStringLiteral("Other apps");
}

QPair<QString, int> voiceFor(const RecordStylesSnapshot &snapshot, const QString &rawSlug) {
    const QString slug = RecordStylesSnapshot::normalizedSlug(rawSlug);
    const RecordStylesPersona *persona = snapshot.persona(slug);
    const bool isGlobal = persona ? persona->isGlobal : slug == QLatin1String("global");
    const QString canonical = RecordSpaceBuilder::canonicalPersonaName(persona ? persona->displayName : QString(), isGlobal);
    QString style;
    if (!canonical.isEmpty())
        style = voiceTitleFromPersona(snapshot, persona);
    else
        style = persona ? persona->displayName : QStringLiteral("Other apps");
    return {style, RecordSpaceBuilder::slotOf(canonical, persona)};
}

QPair<QString, int> namedFor(const RecordStylesSnapshot &snapshot, const QString &rawSlug, const QString &preset) {
    const QString slug = RecordStylesSnapshot::normalizedSlug(rawSlug);
    const RecordStylesPersona *persona = snapshot.persona(slug);
    const bool isGlobal = persona ? persona->isGlobal : slug == QLatin1String("global");
    QString canonical = RecordSpaceBuilder::canonicalPersonaName(persona ? persona->displayName : QString(), isGlobal);
    if (canonical.isEmpty())
        canonical = QStringLiteral("Other Apps");
    const QString card = !preset.isEmpty() ? preset
                                           : (persona && !persona->activeCard.isEmpty() ? persona->activeCard
                                                                                        : QStringLiteral("standard"));
    const QString title = RecordSpaceBuilder::styleTitleFor(canonical, card);
    QString style = title;
    style.replace(QLatin1Char('-'), QLatin1Char(' '));
    return {sentence(style), RecordSpaceBuilder::slotOf(canonical, persona)};
}

QStringList appsByUse(const QMap<QString, int> &apps) {
    QVector<QPair<QString, int>> entries;
    for (auto it = apps.cbegin(); it != apps.cend(); ++it) {
        if (!it.key().isEmpty())
            entries.append({it.key(), it.value()});
    }
    std::stable_sort(entries.begin(), entries.end(), [](const QPair<QString, int> &a, const QPair<QString, int> &b) {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    });
    QStringList result;
    for (const auto &entry : entries)
        result.append(entry.first);
    return result;
}

QStringList appNamesFor(const RecordStylesSnapshot *snapshot, const QStringList &apps) {
    QStringList names;
    for (const QString &app : apps)
        names.append(RecordSpaceBuilder::appLabel(snapshot, app));
    return names;
}

QVariantMap footMap(const QString &label, const QString &action, const QString &icon, const QString &objectName,
                    const QString &tab = {}) {
    QVariantMap map{
        {QStringLiteral("label"), label},
        {QStringLiteral("action"), action},
        {QStringLiteral("icon"), icon},
        {QStringLiteral("objectName"), objectName},
    };
    if (!tab.isEmpty())
        map.insert(QStringLiteral("tab"), tab);
    return map;
}

} // namespace

RecordMemoryForest RecordMemoryForest::fromJson(const QJsonObject &forest) {
    std::function<RecordMemoryNode(const QJsonObject &)> nodeFromJson = [&](const QJsonObject &object) {
        RecordMemoryNode node;
        node.id = object.value(QStringLiteral("id")).toString();
        node.canonicalWords = object.value(QStringLiteral("canonical_words")).toString();
        node.state = object.value(QStringLiteral("state")).toString(QStringLiteral("active"));
        node.origin = object.value(QStringLiteral("origin")).toString(QStringLiteral("unknown"));
        node.createdAt = object.value(QStringLiteral("created_at")).toString();
        return node;
    };
    auto aliasesFromJson = [](const QJsonValue &value) {
        QVector<RecordMemoryAlias> aliases;
        for (const QJsonValue &entry : value.toArray()) {
            const QJsonObject object = entry.toObject();
            RecordMemoryAlias alias;
            alias.heardForm = object.value(QStringLiteral("heard_form")).toString();
            alias.aliasSource = object.value(QStringLiteral("alias_source")).toString();
            alias.state = object.value(QStringLiteral("state")).toString(QStringLiteral("active"));
            aliases.append(alias);
        }
        return aliases;
    };
    std::function<QVector<RecordMemoryTree>(const QJsonArray &)> treesFromJson = [&](const QJsonArray &array) {
        QVector<RecordMemoryTree> trees;
        for (const QJsonValue &value : array) {
            const QJsonObject object = value.toObject();
            RecordMemoryTree tree;
            tree.node = nodeFromJson(object.value(QStringLiteral("node")).toObject());
            tree.aliases = aliasesFromJson(object.value(QStringLiteral("aliases")));
            tree.children = treesFromJson(object.value(QStringLiteral("children")).toArray());
            trees.append(tree);
        }
        return trees;
    };
    RecordMemoryForest result;
    result.trees = treesFromJson(forest.value(QStringLiteral("trees")).toArray());
    return result;
}

QString RecordStylesSnapshot::normalizedSlug(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QStringLiteral("default"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("global");
    return trimmed;
}

QString RecordStylesSnapshot::normalizedCard(const QString &raw) {
    const QString value = raw.trimmed().toLower();
    if (value == QLatin1String("formal"))
        return QStringLiteral("formal");
    if (value == QLatin1String("custom") || value == QLatin1String("free_flowing"))
        return QStringLiteral("custom");
    return QStringLiteral("standard");
}

RecordStylesSnapshot RecordStylesSnapshot::fromJson(const QJsonObject &snapshot) {
    RecordStylesSnapshot result;
    for (const QJsonValue &value : snapshot.value(QStringLiteral("personas")).toArray()) {
        const QJsonObject object = value.toObject();
        RecordStylesPersona persona;
        persona.slug = normalizedSlug(object.value(QStringLiteral("slug")).toString());
        persona.displayName = object.value(QStringLiteral("display_name")).toString();
        persona.isGlobal = object.value(QStringLiteral("is_global")).toBool(persona.slug == QLatin1String("global"));
        persona.sortIndex = object.value(QStringLiteral("sort_index")).toInt(0);
        persona.activeCard = normalizedCard(object.value(QStringLiteral("active_card")).toString(QStringLiteral("standard")));
        result.personas.append(persona);
    }
    for (const QJsonValue &value : snapshot.value(QStringLiteral("apps")).toArray()) {
        const QJsonObject object = value.toObject();
        RecordStylesApp app;
        app.bundleId = object.value(QStringLiteral("bundle_id")).toString();
        app.name = object.value(QStringLiteral("name")).toString().trimmed();
        app.personaSlug = normalizedSlug(object.value(QStringLiteral("persona_slug")).toString(QStringLiteral("global")));
        app.placement = object.value(QStringLiteral("placement")).toString(QStringLiteral("assigned"));
        app.useCount = object.value(QStringLiteral("use_count")).toInteger(0);
        if (object.value(QStringLiteral("override")).isObject())
            app.overrideCard = normalizedCard(object.value(QStringLiteral("override")).toObject()
                                                  .value(QStringLiteral("card")).toString(QStringLiteral("standard")));
        result.apps.append(app);
    }
    return result;
}

const RecordStylesPersona *RecordStylesSnapshot::persona(const QString &slug) const {
    const QString key = normalizedSlug(slug);
    for (const RecordStylesPersona &item : personas) {
        if (item.slug == key)
            return &item;
    }
    return nullptr;
}

const RecordStylesApp *RecordStylesSnapshot::app(const QString &bundleId) const {
    for (const RecordStylesApp &item : apps) {
        if (item.bundleId.compare(bundleId, Qt::CaseInsensitive) == 0)
            return &item;
    }
    return nullptr;
}

bool RecordSpaceVoice::everUsed() const {
    return usedEdit || usedHey;
}

QString RecordSpaceVoice::howToTab() const {
    return (!usedEdit || usedHey) ? QStringLiteral("edit") : QStringLiteral("hey");
}

RecordSpaceVoice RecordSpaceVoice::none() {
    return {};
}

QString RecordSpaceWord::id() const {
    return key.isEmpty() ? text : key;
}

RecordSpaceWords RecordSpaceWords::notLoaded() {
    return {};
}

int RecordSpaceStyles::totalTakes() const {
    int total = 0;
    for (const RecordSpaceStyleRow &row : rows)
        total += row.takes;
    return total;
}

QMap<QString, int> RecordSpaceStyles::percents() const {
    QMap<QString, int> result;
    const int total = totalTakes();
    if (total <= 0)
        return result;
    QVector<qint64> base;
    QVector<qint64> left;
    base.reserve(rows.size());
    left.reserve(rows.size());
    qint64 baseSum = 0;
    for (const RecordSpaceStyleRow &row : rows) {
        const qint64 scaled = static_cast<qint64>(row.takes) * 100;
        base.append(scaled / total);
        left.append(scaled % total);
        baseSum += scaled / total;
    }
    QVector<int> order;
    for (int i = 0; i < rows.size(); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        if (left.at(a) != left.at(b))
            return left.at(a) > left.at(b);
        return a < b;
    });
    const int remaining = 100 - static_cast<int>(baseSum);
    for (int i = 0; i < qMin(remaining, order.size()); ++i)
        ++base[order.at(i)];
    for (int i = 0; i < rows.size(); ++i) {
        if (!result.contains(rows.at(i).id()))
            result.insert(rows.at(i).id(), static_cast<int>(base.at(i)));
    }
    return result;
}

RecordSpaceStyles RecordSpaceStyles::notLoaded() {
    return {};
}

QStringList RecordSpaceCopy::voiceAsks() {
    return {QStringLiteral("Make this a short reply in Hindi"), QStringLiteral("Turn this into bullets")};
}

QVector<QPair<QString, QString>> RecordSpaceCopy::dictionaryExamples() {
    return {
        {QStringLiteral("nama metro"), QStringLiteral("Namma Metro")},
        {QStringLiteral("Riya"), QStringLiteral("Rhea")},
    };
}

QVector<RecordSpaceCopy::StyleExample> RecordSpaceCopy::stylesExamples() {
    return {
        {QStringLiteral("slack.exe"), QStringLiteral("Slack"), QStringLiteral("running 5 min late")},
        {QStringLiteral("olk.exe"), QStringLiteral("Outlook"),
         QStringLiteral("Hi Ravi, running five minutes late.")},
    };
}

QString RecordSpaceCopy::voiceFirstLine(const RecordHowToKeys &keys) {
    if (!keys.heyKivi.isEmpty())
        return QStringLiteral("Select text, press ") + keys.heyKivi.join(QStringLiteral(" + "))
               + QStringLiteral(" and ask for changes");
    return QStringLiteral("Turn on the Hey Kivi key in Settings first.");
}

QString RecordSpaceCopy::voiceLabel(const RecordSpaceVoice &voice) {
    return QStringLiteral("Voice edit and Hey Kivi. ")
           + RecordCopy::plural(voice.edits, QStringLiteral("voice edit"), QStringLiteral("voice edits"))
           + QStringLiteral(" and ")
           + RecordCopy::plural(voice.asks, QStringLiteral("Hey Kivi ask"), QStringLiteral("Hey Kivi asks"))
           + QStringLiteral(" today");
}

bool RecordSpaceCopy::isSeeded(const RecordSpaceWords &words) {
    if (words.total.has_value() && *words.total >= 1 && *words.total <= 3)
        return words.newWords.isEmpty() && !words.recentWords.isEmpty();
    return false;
}

RecordSpaceCopy::DictionaryMode RecordSpaceCopy::mode(const RecordSpaceWords &words, bool firstDay) {
    if (!firstDay && words.total.has_value() && *words.total > 0) {
        if (!words.newWords.isEmpty())
            return DictionaryMode::New;
        return DictionaryMode::Recent;
    }
    return DictionaryMode::Empty;
}

QString RecordSpaceCopy::dictionaryLabel(const RecordSpaceWords &words, bool firstDay) {
    switch (mode(words, firstDay)) {
    case DictionaryMode::New:
        return QStringLiteral("Dictionary. ")
               + RecordCopy::plural(words.newWords.size(), QStringLiteral("new word"), QStringLiteral("new words"));
    case DictionaryMode::Recent:
        return QStringLiteral("Dictionary. ")
               + RecordCopy::plural(words.total.value_or(0), QStringLiteral("word"), QStringLiteral("words"));
    case DictionaryMode::Empty:
        break;
    }
    return QStringLiteral("Dictionary. Your words");
}

QString RecordSpaceCopy::fixTip(const QString &heard, const QString &word) {
    if (heard.isEmpty())
        return QStringLiteral("Kivi learned ") + word + QStringLiteral(" from your takes");
    return QStringLiteral("Kivi heard “") + heard + QStringLiteral("” and now writes ") + word;
}

QString RecordSpaceCopy::fixAccessibleName(const QString &heard, const QString &right) {
    if (heard.isEmpty())
        return right;
    return QStringLiteral("Kivi heard ") + heard + QStringLiteral(" and writes ") + right;
}

QString RecordSpaceCopy::firstHeard(const RecordSpaceWord &word) {
    if (word.heard.isEmpty())
        return {};
    const QString first = word.heard.split(QLatin1Char(',')).constFirst().trimmed();
    return first.isEmpty() ? QString() : first;
}

bool RecordSpaceCopy::stylesToday(const RecordSpaceStyles &styles) {
    return styles.loaded && styles.spokeToday && styles.totalTakes() > 0;
}

QString RecordSpaceCopy::stylesLabel(const RecordSpaceStyles &styles) {
    if (!stylesToday(styles))
        return QStringLiteral("Styles. Sound like you");
    return QStringLiteral("Styles. ")
           + RecordCopy::plural(styles.rows.size(), QStringLiteral("style"), QStringLiteral("styles"))
           + QStringLiteral(" today");
}

QString RecordSpaceCopy::soundLine(const RecordSpaceStyles &styles,
                                   const std::function<QString(const QString &)> &appLabel) {
    QStringList parts;
    const int limit = qMin(2, styles.rows.size());
    for (int i = 0; i < limit; ++i) {
        const RecordSpaceStyleRow &row = styles.rows.at(i);
        if (row.apps.isEmpty())
            continue;
        const QString style = i == 0 ? row.style : row.style.toLower();
        parts.append(style + QStringLiteral(" in ") + appLabel(row.apps.constFirst()));
    }
    if (!parts.isEmpty())
        return parts.join(QStringLiteral(", "));
    return QStringLiteral("Kivi matches each app’s tone");
}

QStringList RecordSpaceBuilder::slotOrder() {
    return {QStringLiteral("Work Messaging"), QStringLiteral("Email"), QStringLiteral("Personal Messaging"),
            QStringLiteral("Other Apps"), QStringLiteral("Developer")};
}

RecordSpaceVoice RecordSpaceBuilder::voice(const QVector<RecordHistoryTake> &takes,
                                           const RecordHomeConversations &conversations,
                                           const QDateTime &nowLocal) {
    const QDate today = nowLocal.toLocalTime().date();
    auto isToday = [&](const QDateTime &utc) {
        return utc.isValid() && utc.toUTC().toLocalTime().date() == today;
    };
    int editTakesToday = 0;
    for (const RecordHistoryTake &take : takes) {
        if (take.captureMode == QLatin1String("edit") && isToday(take.timestampUtc)
            && !RecordRecent::isUnfinishedStatus(take.status)
            && !take.displayText().trimmed().isEmpty())
            ++editTakesToday;
    }
    int editTurns = 0;
    for (const QDateTime &turn : conversations.editTurns) {
        if (isToday(turn))
            ++editTurns;
    }
    int turns = 0;
    for (const QDateTime &turn : conversations.turns) {
        if (isToday(turn))
            ++turns;
    }
    bool usedEdit = conversations.usedEdit;
    if (!usedEdit) {
        for (const RecordHistoryTake &take : takes) {
            if (take.captureMode == QLatin1String("edit")) {
                usedEdit = true;
                break;
            }
        }
    }
    RecordSpaceVoice result;
    result.edits = editTakesToday + editTurns;
    result.asks = qMax(0, turns - editTurns);
    result.usedEdit = usedEdit;
    result.usedHey = conversations.usedHey;
    return result;
}

std::optional<QDateTime> RecordSpaceBuilder::parseDate(const QString &raw) {
    if (!raw.contains(QLatin1Char('T')))
        return std::nullopt;
    QDateTime parsed = QDateTime::fromString(raw, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(raw, Qt::ISODate);
    if (!parsed.isValid())
        return std::nullopt;
    static const QRegularExpression zoneSuffix(QStringLiteral("(Z|[+-]\\d\\d:?\\d\\d)$"));
    if (!zoneSuffix.match(raw.trimmed()).hasMatch())
        parsed.setTimeZone(QTimeZone::UTC);
    return parsed.toUTC();
}

QVector<RecordSpaceWord> RecordSpaceBuilder::words(const RecordMemoryForest &forest) {
    QVector<RecordSpaceWord> output;
    QSet<QString> seenIds;
    std::function<void(const RecordMemoryTree &)> walk = [&](const RecordMemoryTree &tree) {
        const RecordMemoryNode &node = tree.node;
        if (node.state == QLatin1String("active") && !seenIds.contains(node.id)) {
            seenIds.insert(node.id);
            const QString canonical = node.canonicalWords.trimmed();
            if (!canonical.isEmpty()) {
                QStringList aliases;
                QSet<QString> seenAliases;
                for (const RecordMemoryAlias &alias : tree.aliases) {
                    if (alias.aliasSource == QLatin1String("generated") || alias.state != QLatin1String("active"))
                        continue;
                    const QString heard = alias.heardForm.trimmed();
                    if (heard.isEmpty())
                        continue;
                    const QString lower = heard.toLower();
                    if (lower == canonical.toLower() || seenAliases.contains(lower))
                        continue;
                    seenAliases.insert(lower);
                    aliases.append(heard);
                    if (aliases.size() >= 2)
                        break;
                }
                RecordSpaceWord word;
                word.key = node.id;
                word.text = canonical;
                word.heard = aliases.join(QStringLiteral(", "));
                word.learned = node.origin.compare(QStringLiteral("kivi"), Qt::CaseInsensitive) == 0;
                word.createdAtUtc = parseDate(node.createdAt);
                output.append(word);
            }
        }
        for (const RecordMemoryTree &child : tree.children)
            walk(child);
    };
    for (const RecordMemoryTree &tree : forest.trees)
        walk(tree);
    return output;
}

RecordSpaceWords RecordSpaceBuilder::dictionary(const QVector<RecordSpaceWord> &words, const QDateTime &now) {
    const QDateTime nowUtc = utcOf(now);
    const QDateTime weekAgo = nowUtc.addDays(-7);
    QVector<RecordSpaceWord> filtered;
    for (const RecordSpaceWord &word : words) {
        if (word.createdAtUtc.has_value() && *word.createdAtUtc <= nowUtc)
            filtered.append(word);
    }
    QVector<RecordSpaceWord> newWords;
    for (const RecordSpaceWord &word : filtered) {
        if (word.learned && word.createdAtUtc.has_value() && *word.createdAtUtc >= weekAgo)
            newWords.append(word);
    }
    std::stable_sort(newWords.begin(), newWords.end(), [](const RecordSpaceWord &a, const RecordSpaceWord &b) {
        return *a.createdAtUtc > *b.createdAtUtc;
    });
    QVector<RecordSpaceWord> recentWords;
    if (filtered.isEmpty() && !words.isEmpty()) {
        recentWords = words.mid(0, qMin(3, words.size()));
    } else {
        recentWords = filtered;
        std::stable_sort(recentWords.begin(), recentWords.end(), [](const RecordSpaceWord &a, const RecordSpaceWord &b) {
            if (!a.createdAtUtc.has_value() || !b.createdAtUtc.has_value()) {
                if (a.createdAtUtc.has_value() != b.createdAtUtc.has_value())
                    return a.createdAtUtc.has_value();
                return false;
            }
            return *a.createdAtUtc > *b.createdAtUtc;
        });
        recentWords = recentWords.mid(0, qMin(3, recentWords.size()));
    }
    RecordSpaceWords result;
    result.total = words.size();
    result.newWords = newWords;
    result.recentWords = recentWords;
    return result;
}

QString RecordSpaceBuilder::canonicalPersonaName(const QString &scopeName, bool isGlobal) {
    if (isGlobal)
        return QStringLiteral("Other Apps");
    const QString normalized = scopeName.trimmed().toLower();
    if (normalized == QLatin1String("messaging"))
        return QStringLiteral("Work Messaging");
    if (normalized == QLatin1String("writing") || normalized == QLatin1String("productivity"))
        return QStringLiteral("Other Apps");
    if (normalized == QLatin1String("mail"))
        return QStringLiteral("Email");
    if (normalized == QLatin1String("sales & support"))
        return QStringLiteral("Work Messaging");
    for (const QString &name : slotOrder()) {
        if (name.toLower() == normalized)
            return name;
    }
    return {};
}

QString RecordSpaceBuilder::styleTitleFor(const QString &canonicalPersona, const QString &card) {
    QHash<QString, QString> titles;
    if (canonicalPersona == QLatin1String("Personal Messaging"))
        titles = {{QStringLiteral("standard"), QStringLiteral("natural")},
                  {QStringLiteral("custom"), QStringLiteral("very casual")},
                  {QStringLiteral("formal"), QStringLiteral("polished")}};
    else if (canonicalPersona == QLatin1String("Work Messaging"))
        titles = {{QStringLiteral("standard"), QStringLiteral("clear")},
                  {QStringLiteral("custom"), QStringLiteral("casual")},
                  {QStringLiteral("formal"), QStringLiteral("formal")}};
    else if (canonicalPersona == QLatin1String("Email"))
        titles = {{QStringLiteral("standard"), QStringLiteral("professional")},
                  {QStringLiteral("custom"), QStringLiteral("friendly")},
                  {QStringLiteral("formal"), QStringLiteral("formal")}};
    else if (canonicalPersona == QLatin1String("Developer"))
        titles = {{QStringLiteral("standard"), QStringLiteral("clear")},
                  {QStringLiteral("custom"), QStringLiteral("concise")},
                  {QStringLiteral("formal"), QStringLiteral("structured")}};
    else
        titles = {{QStringLiteral("standard"), QStringLiteral("balanced")},
                  {QStringLiteral("custom"), QStringLiteral("minimal")},
                  {QStringLiteral("formal"), QStringLiteral("polished")}};
    return titles.value(card, card);
}

int RecordSpaceBuilder::slotOf(const QString &canonical, const RecordStylesPersona *persona) {
    const QStringList order = slotOrder();
    const int index = canonical.isEmpty() ? -1 : order.indexOf(canonical);
    if (index >= 0)
        return index;
    return order.size() + (persona ? persona->sortIndex : 0);
}

QString RecordSpaceBuilder::slotColorKey(int slot) {
    switch (slot) {
    case 0:
        return QStringLiteral("work");
    case 1:
        return QStringLiteral("email");
    case 2:
        return QStringLiteral("personal");
    case 4:
        return QStringLiteral("developer");
    default:
        return QStringLiteral("other");
    }
}

QString RecordSpaceBuilder::fallbackAppLabel(const QString &key) {
    QString text = key.trimmed();
    if (text.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        text.chop(4);
    } else if (text.contains(QLatin1Char('.'))) {
        text = text.mid(text.lastIndexOf(QLatin1Char('.')) + 1);
    }
    if (!text.isEmpty()) {
        text[0] = text[0].toUpper();
        return text;
    }
    return key;
}

QString RecordSpaceBuilder::appLabel(const RecordStylesSnapshot *snapshot, const QString &key) {
    if (snapshot) {
        const RecordStylesApp *app = snapshot->app(key);
        if (app) {
            const QString name = app->name.trimmed();
            if (!name.isEmpty())
                return name;
            return fallbackAppLabel(app->bundleId);
        }
    }
    return fallbackAppLabel(key);
}

RecordSpaceStyles RecordSpaceBuilder::styles(const std::optional<RecordStylesSnapshot> &snapshot,
                                             const QVector<RecordTakeStyle> &tracked) {
    if (!snapshot.has_value())
        return RecordSpaceStyles::notLoaded();
    return styles(*snapshot, tracked);
}

RecordSpaceStyles RecordSpaceBuilder::styles(const RecordStylesSnapshot &snapshot,
                                             const QVector<RecordTakeStyle> &tracked) {
    const bool hasTracked = !tracked.isEmpty();
    QVector<StyleEntry> entries;
    auto countEntry = [&](const QString &style, int slot, const QString &app, int amount) {
        int index = -1;
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).style == style) {
                index = i;
                break;
            }
        }
        if (index < 0) {
            StyleEntry entry;
            entry.style = style;
            entry.slot = slot;
            entry.insertion = entries.size();
            entries.append(entry);
            index = entries.size() - 1;
        }
        entries[index].slot = qMin(entries[index].slot, slot);
        entries[index].apps[app] = entries[index].apps.value(app) + amount;
    };

    QVector<RecordSpaceStyleRow> rows;
    if (hasTracked) {
        for (const RecordTakeStyle &item : tracked) {
            const auto voice = voiceFor(snapshot, item.personaSlug);
            countEntry(voice.first, voice.second, item.appKey, 1);
        }
        for (const StyleEntry &entry : entries) {
            RecordSpaceStyleRow row;
            row.style = entry.style;
            row.slot = entry.slot;
            row.apps = appsByUse(entry.apps);
            row.appNames = appNamesFor(&snapshot, row.apps);
            int takes = 0;
            for (auto it = entry.apps.cbegin(); it != entry.apps.cend(); ++it)
                takes += it.value();
            row.takes = takes;
            rows.append(row);
        }
        std::stable_sort(rows.begin(), rows.end(), [&](const RecordSpaceStyleRow &a, const RecordSpaceStyleRow &b) {
            if (a.takes != b.takes)
                return a.takes > b.takes;
            if (a.slot != b.slot)
                return a.slot < b.slot;
            int ia = 0, ib = 0;
            for (const StyleEntry &e : entries) {
                if (e.style == a.style)
                    ia = e.insertion;
                if (e.style == b.style)
                    ib = e.insertion;
            }
            return ia < ib;
        });
    } else {
        for (const RecordStylesApp &app : snapshot.apps) {
            if (!(app.placement == QLatin1String("assigned") || app.useCount > 0))
                continue;
            const QString slug = RecordStylesSnapshot::normalizedSlug(app.personaSlug);
            const auto named = namedFor(snapshot, slug, app.overrideCard);
            countEntry(named.first, named.second, app.bundleId, static_cast<int>(qMax<qint64>(1, app.useCount)));
        }
        for (const StyleEntry &entry : entries) {
            RecordSpaceStyleRow row;
            row.style = entry.style;
            row.slot = entry.slot;
            row.apps = appsByUse(entry.apps);
            row.appNames = appNamesFor(&snapshot, row.apps);
            row.takes = 0;
            rows.append(row);
        }
        std::stable_sort(rows.begin(), rows.end(), [](const RecordSpaceStyleRow &a, const RecordSpaceStyleRow &b) {
            if (a.slot != b.slot)
                return a.slot < b.slot;
            return a.style < b.style;
        });
    }
    RecordSpaceStyles result;
    result.loaded = true;
    result.spokeToday = hasTracked;
    result.rows = rows;
    return result;
}

QVariantMap RecordSpaceBuilder::voiceView(const RecordSpaceVoice &voice, const RecordHowToKeys &keys, bool firstDay) {
    QVariantMap map;
    map.insert(QStringLiteral("space"), QStringLiteral("voice"));
    map.insert(QStringLiteral("objectName"), QStringLiteral("Record.Space.Voice"));
    map.insert(QStringLiteral("name"), QStringLiteral("Voice edit and Hey Kivi"));
    const bool askMode = !voice.everUsed() || firstDay;
    map.insert(QStringLiteral("label"),
               askMode ? QStringLiteral("Voice edit and Hey Kivi. Ask Kivi") : RecordSpaceCopy::voiceLabel(voice));
    map.insert(QStringLiteral("mode"), askMode ? QStringLiteral("voiceAsk") : QStringLiteral("voiceUsed"));
    QVariantList asks;
    for (const QString &ask : RecordSpaceCopy::voiceAsks())
        asks.append(QVariantMap{{QStringLiteral("text"), ask}});
    map.insert(QStringLiteral("asks"), asks);
    if (askMode) {
        map.insert(QStringLiteral("big"), QStringLiteral("Ask Kivi"));
        map.insert(QStringLiteral("sub"), RecordSpaceCopy::voiceFirstLine(keys));
    } else {
        QVariantList stats;
        stats.append(QVariantMap{
            {QStringLiteral("n"), voice.edits},
            {QStringLiteral("text"), RecordCopy::number(voice.edits)},
            {QStringLiteral("label"), voice.edits == 1 ? QStringLiteral("voice edit") : QStringLiteral("voice edits")},
            {QStringLiteral("tip"), QStringLiteral("Voice edits today")},
            {QStringLiteral("accessibleName"), RecordCopy::number(voice.edits) + QStringLiteral(" ")
                                                   + (voice.edits == 1 ? QStringLiteral("voice edit")
                                                                       : QStringLiteral("voice edits"))},
        });
        stats.append(QVariantMap{
            {QStringLiteral("n"), voice.asks},
            {QStringLiteral("text"), RecordCopy::number(voice.asks)},
            {QStringLiteral("label"), voice.asks == 1 ? QStringLiteral("Hey Kivi ask") : QStringLiteral("Hey Kivi asks")},
            {QStringLiteral("tip"), QStringLiteral("Hey Kivi asks today")},
            {QStringLiteral("accessibleName"), RecordCopy::number(voice.asks) + QStringLiteral(" ")
                                                   + (voice.asks == 1 ? QStringLiteral("Hey Kivi ask")
                                                                      : QStringLiteral("Hey Kivi asks"))},
        });
        map.insert(QStringLiteral("stats"), stats);
        map.insert(QStringLiteral("askLabel"), QStringLiteral("Ask Kivi"));
    }
    map.insert(QStringLiteral("foot"), footMap(QStringLiteral("How it works"), QStringLiteral("howItWorks"), QString(),
                                               QStringLiteral("Record.Space.VoiceFoot"), voice.howToTab()));
    return map;
}

QVariantMap RecordSpaceBuilder::dictionaryView(const RecordSpaceWords &words, bool firstDay) {
    QVariantMap map;
    map.insert(QStringLiteral("space"), QStringLiteral("dictionary"));
    map.insert(QStringLiteral("objectName"), QStringLiteral("Record.Space.Dictionary"));
    map.insert(QStringLiteral("name"), QStringLiteral("Dictionary"));
    map.insert(QStringLiteral("label"), RecordSpaceCopy::dictionaryLabel(words, firstDay));

    auto fixesFor = [](const QVector<RecordSpaceWord> &items, bool withTips, QStringList *seen) {
        QVariantList fixes;
        for (const RecordSpaceWord &word : items) {
            const QString heard = RecordSpaceCopy::firstHeard(word);
            if (seen && seen->contains(word.id()))
                continue;
            if (seen)
                seen->append(word.id());
            fixes.append(QVariantMap{
                {QStringLiteral("heard"), heard},
                {QStringLiteral("right"), word.text},
                {QStringLiteral("tooltip"), withTips ? RecordSpaceCopy::fixTip(heard, word.text) : QString()},
                {QStringLiteral("accessibleName"), RecordSpaceCopy::fixAccessibleName(heard, word.text)},
            });
        }
        return fixes;
    };

    if (RecordSpaceCopy::isSeeded(words)) {
        map.insert(QStringLiteral("mode"), QStringLiteral("dictionarySeeded"));
        map.insert(QStringLiteral("big"), QStringLiteral("Your words"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Names Kivi spells your way"));
        QVariantList chips;
        for (const RecordSpaceWord &word : words.recentWords.mid(0, qMin(2, words.recentWords.size())))
            chips.append(QVariantMap{{QStringLiteral("text"), word.text}});
        map.insert(QStringLiteral("chips"), chips);
        map.insert(QStringLiteral("foot"), footMap(QStringLiteral("Add word"), QStringLiteral("addWord"),
                                                   QStringLiteral("plus"), QStringLiteral("Record.Space.DictionaryFoot")));
        return map;
    }
    switch (RecordSpaceCopy::mode(words, firstDay)) {
    case RecordSpaceCopy::DictionaryMode::New: {
        map.insert(QStringLiteral("mode"), QStringLiteral("dictionaryNew"));
        map.insert(QStringLiteral("big"), RecordCopy::number(words.newWords.size()));
        map.insert(QStringLiteral("unit"),
                   words.newWords.size() == 1 ? QStringLiteral("new word") : QStringLiteral("new words"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Learned from your takes"));
        QStringList seen;
        map.insert(QStringLiteral("fixes"),
                   fixesFor(words.newWords.mid(0, qMin(3, words.newWords.size())), true, &seen));
        map.insert(QStringLiteral("fixSpacing"), 8);
        map.insert(QStringLiteral("foot"), footMap(QStringLiteral("Review"), QStringLiteral("review"), QString(),
                                                   QStringLiteral("Record.Space.DictionaryFoot")));
        break;
    }
    case RecordSpaceCopy::DictionaryMode::Recent: {
        map.insert(QStringLiteral("mode"), QStringLiteral("dictionaryRecent"));
        map.insert(QStringLiteral("big"), RecordCopy::number(words.total.value_or(0)));
        map.insert(QStringLiteral("unit"), words.total.value_or(0) == 1 ? QStringLiteral("word") : QStringLiteral("words"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Recently added"));
        QStringList seen;
        map.insert(QStringLiteral("fixes"),
                   fixesFor(words.recentWords.mid(0, qMin(3, words.recentWords.size())), true, &seen));
        map.insert(QStringLiteral("fixSpacing"), 8);
        break;
    }
    case RecordSpaceCopy::DictionaryMode::Empty:
    default: {
        map.insert(QStringLiteral("mode"), QStringLiteral("dictionaryEmpty"));
        map.insert(QStringLiteral("big"), QStringLiteral("Your words"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Kivi spells names and phrases your way"));
        QVariantList fixes;
        for (const auto &example : RecordSpaceCopy::dictionaryExamples()) {
            fixes.append(QVariantMap{
                {QStringLiteral("heard"), example.first},
                {QStringLiteral("right"), example.second},
                {QStringLiteral("tooltip"), QString()},
                {QStringLiteral("accessibleName"), RecordSpaceCopy::fixAccessibleName(example.first, example.second)},
            });
        }
        map.insert(QStringLiteral("fixes"), fixes);
        map.insert(QStringLiteral("fixSpacing"), 10);
        map.insert(QStringLiteral("foot"), footMap(QStringLiteral("Add word"), QStringLiteral("addWord"),
                                                   QStringLiteral("plus"), QStringLiteral("Record.Space.DictionaryFoot")));
        break;
    }
    }
    return map;
}

QVariantMap RecordSpaceBuilder::stylesView(const RecordSpaceStyles &styles) {
    QVariantMap map;
    map.insert(QStringLiteral("space"), QStringLiteral("styles"));
    map.insert(QStringLiteral("objectName"), QStringLiteral("Record.Space.Styles"));
    map.insert(QStringLiteral("name"), QStringLiteral("Styles"));
    map.insert(QStringLiteral("label"), RecordSpaceCopy::stylesLabel(styles));
    const bool today = RecordSpaceCopy::stylesToday(styles);

    if (!today && styles.rows.isEmpty()) {
        map.insert(QStringLiteral("mode"), QStringLiteral("stylesExamples"));
        map.insert(QStringLiteral("big"), QStringLiteral("Sound like you"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Same words, the right tone for each app"));
        QVariantList examples;
        for (const RecordSpaceCopy::StyleExample &example : RecordSpaceCopy::stylesExamples()) {
            examples.append(QVariantMap{
                {QStringLiteral("app"), example.app},
                {QStringLiteral("name"), example.name},
                {QStringLiteral("text"), example.text},
                {QStringLiteral("letter"), firstLetter(example.name)},
                {QStringLiteral("accessibleName"), example.name + QStringLiteral(": ") + example.text},
            });
        }
        map.insert(QStringLiteral("examples"), examples);
        map.insert(QStringLiteral("legend"), QVariantList());
        map.insert(QStringLiteral("bar"), QVariantList());
        map.insert(QStringLiteral("foot"), footMap(QStringLiteral("Choose styles"), QStringLiteral("chooseStyles"),
                                                   QString(), QStringLiteral("Record.Space.StylesFoot")));
        return map;
    }

    const QMap<QString, int> percents = styles.percents();
    if (today) {
        map.insert(QStringLiteral("mode"), QStringLiteral("stylesToday"));
        map.insert(QStringLiteral("big"), RecordCopy::number(styles.rows.size()));
        map.insert(QStringLiteral("unit"),
                   styles.rows.size() == 1 ? QStringLiteral("style today") : QStringLiteral("styles today"));
        map.insert(QStringLiteral("sub"), QStringLiteral("Kivi matched each app’s tone"));
    } else {
        map.insert(QStringLiteral("mode"), QStringLiteral("stylesSound"));
        map.insert(QStringLiteral("big"), QStringLiteral("Sound like you"));
        const QVariantMap self = map;
        map.insert(QStringLiteral("sub"),
                   RecordSpaceCopy::soundLine(styles, [&](const QString &app) {
                       for (const RecordSpaceStyleRow &row : styles.rows) {
                           const qsizetype index = row.apps.indexOf(app);
                           if (index >= 0 && index < row.appNames.size())
                               return row.appNames.at(index);
                       }
                       return fallbackAppLabel(app);
                   }));
    }

    QVariantList bar;
    QStringList barNames;
    if (today) {
        for (const RecordSpaceStyleRow &row : styles.rows) {
            const int percent = percents.value(row.id());
            bar.append(QVariantMap{
                {QStringLiteral("style"), row.style},
                {QStringLiteral("slot"), row.slot},
                {QStringLiteral("colorKey"), slotColorKey(row.slot)},
                {QStringLiteral("takes"), row.takes},
                {QStringLiteral("percent"), percent},
                {QStringLiteral("tooltip"), row.style + QStringLiteral(": ")
                                                + RecordCopy::plural(row.takes, QStringLiteral("take"),
                                                                     QStringLiteral("takes"))},
            });
            barNames.append(row.style + QStringLiteral(" ") + QString::number(percent) + QStringLiteral("%"));
        }
    }
    map.insert(QStringLiteral("bar"), bar);
    if (today)
        map.insert(QStringLiteral("barLabel"), barNames.join(QStringLiteral(", ")));

    QVariantList legend;
    const int legendLimit = today ? 5 : 3;
    const int iconLimit = today ? 4 : 3;
    for (const RecordSpaceStyleRow &row : styles.rows.mid(0, qMin(legendLimit, styles.rows.size()))) {
        QVariantList icons;
        const int iconCount = qMin(iconLimit, row.apps.size());
        for (int i = 0; i < iconCount; ++i) {
            const QString label = i < row.appNames.size() ? row.appNames.at(i) : fallbackAppLabel(row.apps.at(i));
            icons.append(QVariantMap{
                {QStringLiteral("app"), row.apps.at(i)},
                {QStringLiteral("label"), label},
                {QStringLiteral("letter"), firstLetter(label)},
            });
        }
        const int percent = today ? percents.value(row.id()) : -1;
        legend.append(QVariantMap{
            {QStringLiteral("style"), row.style},
            {QStringLiteral("slot"), row.slot},
            {QStringLiteral("colorKey"), slotColorKey(row.slot)},
            {QStringLiteral("percent"), percent},
            {QStringLiteral("icons"), icons},
            {QStringLiteral("accessibleName"),
             today ? row.style + QStringLiteral(", ") + QString::number(percent) + QStringLiteral("%") : row.style},
        });
    }
    map.insert(QStringLiteral("legend"), legend);
    if (!today) {
        map.insert(QStringLiteral("foot"), footMap(QStringLiteral("Choose styles"), QStringLiteral("chooseStyles"),
                                                   QString(), QStringLiteral("Record.Space.StylesFoot")));
    }
    return map;
}

QVariantMap RecordSpaceBuilder::voiceCard(const QVector<RecordHistoryTake> &takes,
                                          const RecordHomeConversations &conversations,
                                          const QDateTime &nowLocal,
                                          const RecordHowToKeys &keys,
                                          bool firstDay) {
    return voiceView(voice(takes, conversations, nowLocal), keys, firstDay);
}

QVariantMap RecordSpaceBuilder::dictionaryCard(const QVector<RecordSpaceWord> &words,
                                               const QDateTime &now,
                                               bool firstDay) {
    return dictionaryView(dictionary(words, now), firstDay);
}

QVariantMap RecordSpaceBuilder::stylesCard(const std::optional<RecordStylesSnapshot> &snapshot,
                                           const QVector<RecordTakeStyle> &tracked) {
    return stylesView(styles(snapshot, tracked));
}

} // namespace Kivi
