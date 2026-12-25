#include "ui/style_apps_model.h"

#include "core/style_failure.h"
#include "core/style_voice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cstdio>

namespace Kivi {

namespace {

QString personaSlugOf(const QString &raw) {
    const QString slug = raw.trimmed();
    return slug.isEmpty() || slug == QLatin1String("default") ? QStringLiteral("global") : slug;
}

// StylesApp.HasOwnStyle
bool hasOwnStyle(const QJsonObject &app) {
    const bool hasOverride = app.value(QStringLiteral("override")).isObject();
    const QJsonValue records = app.value(QStringLiteral("rules"));
    const int ruleCount = records.isArray() ? records.toArray().size() : 0;
    if (!hasOverride && ruleCount <= 0)
        return !app.value(QStringLiteral("excluded_rule_ids")).toArray().isEmpty();
    return true;
}

constexpr qint64 kMaxPinFileBytes = 65536;

QString pinFilePath(const QString &cachePath) {
    if (cachePath.isEmpty())
        return {};
    return cachePath + QStringLiteral(".pinned");
}

QSet<QString> pinsFromFile(const QString &cachePath) {
    QSet<QString> pins;
    const QString path = pinFilePath(cachePath);
    if (path.isEmpty())
        return pins;
    const QFileInfo info(path);
    if (!info.isFile() || info.size() >= kMaxPinFileBytes)
        return pins;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return pins;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray())
        return pins;
    for (const QJsonValue &entry : document.array()) {
        if (!entry.isString())
            continue;
        const QString key = styleAppKey(entry.toString());
        if (!key.isEmpty())
            pins.insert(key);
    }
    return pins;
}

void pinsToFile(const QString &cachePath, const QSet<QString> &pins) {
    const QString path = pinFilePath(cachePath);
    if (path.isEmpty())
        return;
    const QString directory = QFileInfo(path).absolutePath();
    if (!directory.isEmpty() && !QDir().mkpath(directory))
        return;
    QStringList keys;
    for (const QString &key : pins)
        keys.append(key);
    keys.sort();
    const QByteArray bytes =
        QJsonDocument(QJsonArray::fromStringList(keys)).toJson(QJsonDocument::Compact);
    const QString temp = path + QStringLiteral(".tmp");
    QFile output(temp);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    if (output.write(bytes) != bytes.size() || !output.flush()) {
        output.close();
        output.remove();
        return;
    }
    output.close();
    if (std::rename(QFile::encodeName(temp).constData(), QFile::encodeName(path).constData()) != 0)
        QFile::remove(temp);
}

// SXTones.FromCard: any unknown card is the balanced "standard".
QString toneOf(const QString &card) {
    const QString value = card.trimmed().toLower();
    if (value == QLatin1String("formal"))
        return value;
    if (value == QLatin1String("custom") || value == QLatin1String("free_flowing"))
        return QStringLiteral("custom");
    return QStringLiteral("standard");
}

} // namespace

StyleAppsModel::StyleAppsModel(const QString &personaSlug, const QList<StyleInstalledApp> &installed,
                               const QString &cachePath, QObject *parent)
    : QObject(parent), m_slug(personaSlugOf(personaSlug)), m_installed(installed),
      m_cachePath(cachePath) {}

void StyleAppsModel::load(const QJsonObject &snapshot, bool fresh) {
    if (!m_cachePath.isEmpty())
        m_pins = pinsFromFile(m_cachePath);
    m_fresh = fresh;
    m_hasRules = snapshot.contains(QStringLiteral("everywhere"));
    m_personas = snapshot.value(QStringLiteral("personas")).toArray();
    m_apps.clear();
    const QJsonArray apps = snapshot.value(QStringLiteral("apps")).toArray();
    for (const QJsonValue &entry : apps) {
        const QJsonObject object = entry.toObject();
        App app;
        app.bundleId = object.value(QStringLiteral("bundle_id")).toString();
        if (app.bundleId.trimmed().isEmpty() || styleAppIsKivi(app.bundleId))
            continue;
        app.name = object.value(QStringLiteral("name")).toString().trimmed();
        app.slug = personaSlugOf(object.value(QStringLiteral("persona_slug")).toString());
        app.placement = object.value(QStringLiteral("placement")).toString();
        if (app.placement.isEmpty())
            app.placement = QStringLiteral("assigned");
        app.suggested = app.placement == QLatin1String("suggested");
        app.hasOwnStyle = hasOwnStyle(object);
        app.useCount = object.value(QStringLiteral("use_count")).toInteger();
        app.lastSeen = object.value(QStringLiteral("last_seen_at")).toString();
        app.ownNote = ownNote(object);
        m_apps.append(app);
    }
    emit changed();
}

QJsonObject StyleAppsModel::persona(const QString &slug) const {
    for (const QJsonValue &entry : m_personas) {
        const QJsonObject object = entry.toObject();
        if (personaSlugOf(object.value(QStringLiteral("slug")).toString()) == slug)
            return object;
    }
    return {};
}

QString StyleAppsModel::globalSlug() const {
    for (const QJsonValue &entry : m_personas) {
        const QJsonObject object = entry.toObject();
        if (object.value(QStringLiteral("is_global")).toBool())
            return personaSlugOf(object.value(QStringLiteral("slug")).toString());
    }
    return QString();
}

// StylesV3Store.OwnNote
QString StyleAppsModel::ownNote(const QJsonObject &app) const {
    const QJsonObject override = app.value(QStringLiteral("override")).toObject();
    const QJsonValue records = app.value(QStringLiteral("rules"));
    const bool excluded = !app.value(QStringLiteral("excluded_rule_ids")).toArray().isEmpty();
    if (override.isEmpty() && records.toArray().isEmpty() && !excluded)
        return QString();

    bool rules = false;
    if (records.isArray()) {
        const QJsonArray array = records.toArray();
        for (const QJsonValue &entry : array) {
            const QJsonObject rule = entry.toObject();
            rules = rules
                    || (rule.value(QStringLiteral("applied")).toBool(true)
                        && !rule.value(QStringLiteral("not_applied")).toBool(false));
        }
    } else {
        rules = !override.value(QStringLiteral("rules_raw")).toString().trimmed().isEmpty();
    }
    const QJsonObject voice =
        persona(personaSlugOf(app.value(QStringLiteral("persona_slug")).toString()));
    const bool tone = !override.isEmpty()
                      && toneOf(override.value(QStringLiteral("card")).toString())
                             != toneOf(voice.value(QStringLiteral("active_card")).toString());

    const QString note =
        tone ? (rules ? QStringLiteral("Has its own tone and custom rules")
                      : QStringLiteral("Has its own tone"))
             : (rules ? QStringLiteral("Has its own custom rules")
                      : QStringLiteral("Has its own settings"));
    if (!excluded)
        return note;
    return !override.isEmpty() || rules
               ? note + QStringLiteral("; some inherited rules are switched off")
               : QStringLiteral("Has inherited rules switched off");
}

const StyleInstalledApp *StyleAppsModel::installedFor(const QString &bundleId) const {
    const QString key = styleAppKey(bundleId);
    for (const StyleInstalledApp &app : m_installed) {
        if (styleAppKey(app.id) == key)
            return &app;
    }
    return nullptr;
}

QString StyleAppsModel::nameOf(const QString &bundleId, const QString &serverName) const {
    if (const StyleInstalledApp *app = installedFor(bundleId))
        return app->name;
    return serverName.isEmpty() ? styleAppFallbackName(bundleId) : serverName;
}

// StylesV3Store.WindowsApps: one server record per app.
QList<StyleAppsModel::App> StyleAppsModel::shownApps() const {
    const auto rank = [this](const App &app) {
        const StyleInstalledApp *installed = installedFor(app.bundleId);
        return std::make_tuple(installed && installed->id == app.bundleId.trimmed().toLower(),
                               app.lastSeen, !app.suggested, app.useCount);
    };
    QList<App> shown;
    QHash<QString, int> byKey;
    for (const App &app : m_apps) {
        const QString key = styleAppKey(app.bundleId);
        const auto found = byKey.constFind(key);
        if (found == byKey.constEnd()) {
            byKey.insert(key, shown.size());
            shown.append(app);
            continue;
        }
        App &kept = shown[found.value()];
        const qint64 total = kept.useCount + app.useCount;
        if (rank(app) > rank(kept))
            kept = app;
        kept.useCount = total;
    }
    QList<App> visible;
    for (const App &app : shown) {
        if (!released(app))
            visible.append(app);
    }
    return visible;
}

// StylesV3Store.IsReleased
bool StyleAppsModel::released(const App &app) const {
    if (app.slug == QLatin1String("global") && app.placement == QLatin1String("assigned")
        && app.useCount == 0 && !app.hasOwnStyle)
        return !m_pins.contains(styleAppKey(app.bundleId));
    return false;
}

void StyleAppsModel::setPinned(const QString &bundleId, bool pinned) {
    const QString key = styleAppKey(bundleId);
    if (key.isEmpty() || m_pins.contains(key) == pinned)
        return;
    if (pinned)
        m_pins.insert(key);
    else
        m_pins.remove(key);
    pinsToFile(m_cachePath, m_pins);
}

void StyleAppsModel::setSearch(const QString &query) {
    const QString trimmed = query.trimmed();
    if (trimmed == m_search)
        return;
    m_search = trimmed;
    emit changed();
}

QVariantMap StyleAppsModel::state() const {
    const QVariantMap all = sections();
    const auto matching = [this, &all](const char *key) {
        QVariantList found;
        const QVariantList rows = all.value(QLatin1String(key)).toList();
        for (const QVariant &row : rows) {
            if (row.toMap().value(QStringLiteral("name")).toString().contains(m_search,
                                                                             Qt::CaseInsensitive))
                found.append(row);
        }
        return found;
    };
    const QVariantList added = matching("added");
    const QVariantList others = matching("others");
    const QString voiceTitle = all.value(QStringLiteral("voiceTitle")).toString();
    QString noMatch;
    if (!m_search.isEmpty() && added.isEmpty() && others.isEmpty())
        noMatch = QStringLiteral("No apps match “") + m_search + QStringLiteral("”.");
    return {{QStringLiteral("voiceTitle"), voiceTitle},
            {QStringLiteral("addedTitle"), QStringLiteral("In ") + voiceTitle},
            {QStringLiteral("addedCount"), int(added.size())},
            {QStringLiteral("added"), added},
            {QStringLiteral("othersTitle"), m_search.isEmpty() ? QStringLiteral("On this PC")
                                                               : QStringLiteral("Add from this PC")},
            {QStringLiteral("othersCount"), int(others.size())},
            {QStringLiteral("others"), others},
            {QStringLiteral("noMatch"), noMatch},
            {QStringLiteral("chooseTitle"), QStringLiteral("Add to ") + voiceTitle}};
}

QVariantMap StyleAppsModel::sections() const {
    const QString global = globalSlug();
    const QString voice = styleVoice(
        persona(m_slug).value(QStringLiteral("display_name")).toString(), m_slug == global);
    const auto row = [this](const QString &bundleId, const QString &name, const QString &caption,
                            const QString &action) {
        const StyleInstalledApp *installed = installedFor(bundleId);
        bool assigning = false;
        for (const Pending &pending : m_pending)
            assigning = assigning || pending.rowId.compare(bundleId, Qt::CaseInsensitive) == 0;
        return QVariantMap{
            {QStringLiteral("bundleId"), bundleId},
            {QStringLiteral("name"), name},
            {QStringLiteral("icon"), installed ? installed->icon : QString()},
            {QStringLiteral("caption"), caption},
            {QStringLiteral("action"), action},
            {QStringLiteral("assigning"), assigning},
            {QStringLiteral("error"),
             m_errorId.compare(bundleId, Qt::CaseInsensitive) == 0 ? m_error : QString()}};
    };

    const QList<App> shown = shownApps();
    QList<App> mine;
    for (const App &app : shown) {
        if (app.slug == m_slug)
            mine.append(app);
    }
    std::stable_sort(mine.begin(), mine.end(), [this](const App &a, const App &b) {
        if (a.useCount != b.useCount)
            return a.useCount > b.useCount;
        return nameOf(a.bundleId, a.name).compare(nameOf(b.bundleId, b.name), Qt::CaseInsensitive)
               < 0;
    });

    const bool removable = voice != QLatin1String("other") && !global.isEmpty();
    QVariantList added;
    QSet<QString> keys;
    for (const App &app : std::as_const(mine)) {
        keys.insert(styleAppKey(app.bundleId));
        added.append(row(app.bundleId, nameOf(app.bundleId, app.name), app.ownNote,
                         removable ? QStringLiteral("Remove") : QString()));
    }

    // Installed apps first, then server apps this computer does not have.
    QList<QPair<QString, QVariantMap>> others;
    const auto offer = [&](const QString &bundleId, const QString &name, const App *record) {
        const QString key = styleAppKey(bundleId);
        if (key.isEmpty() || keys.contains(key))
            return;
        keys.insert(key);
        QString caption;
        if (record && !record->suggested && record->slug != QLatin1String("global")
            && record->slug != global) {
            const QJsonObject owner = persona(record->slug);
            if (!owner.isEmpty())
                caption = QStringLiteral("In ")
                          + styleVoiceTitle(styleVoice(
                              owner.value(QStringLiteral("display_name")).toString(), false));
        }
        others.append({name, row(bundleId, name, caption,
                                 caption.isEmpty() ? QStringLiteral("Add")
                                                   : QStringLiteral("Move here"))});
    };
    for (const StyleInstalledApp &app : m_installed) {
        const App *record = nullptr;
        for (const App &candidate : std::as_const(shown)) {
            if (styleAppKey(candidate.bundleId) == styleAppKey(app.id))
                record = &candidate;
        }
        const bool same = record && record->bundleId.toLower() == app.id;
        offer(same ? record->bundleId : app.id, app.name, record);
    }
    for (const App &app : shown)
        offer(app.bundleId, nameOf(app.bundleId, app.name), &app);
    std::stable_sort(others.begin(), others.end(), [](const auto &a, const auto &b) {
        return a.first.compare(b.first, Qt::CaseInsensitive) < 0;
    });
    QVariantList otherRows;
    for (const auto &entry : std::as_const(others))
        otherRows.append(entry.second);

    return {{QStringLiteral("voiceTitle"), styleVoiceTitle(voice)},
            {QStringLiteral("added"), added},
            {QStringLiteral("others"), otherRows}};
}

void StyleAppsModel::assign(const QString &rowId, const QString &name, const QString &target,
                            Verb verb) {
    if (!m_fresh)
        return;
    const App *current = nullptr;
    for (const App &app : std::as_const(m_apps)) {
        if (app.bundleId.compare(rowId, Qt::CaseInsensitive) == 0)
            current = &app;
    }
    const QString sent = current ? current->bundleId : rowId;
    if (m_pending.contains(sent.toLower()))
        return;
    const QString expected =
        !current || current->suggested ? QStringLiteral("global") : current->slug;
    m_pending.insert(sent.toLower(), {rowId, name, verb});
    m_errorId.clear();
    m_error.clear();
    emit changed();
    emit assignRequested(sent, target, expected);
}

void StyleAppsModel::add(const QString &bundleId) {
    const QVariantList others = sections().value(QStringLiteral("others")).toList();
    for (const QVariant &entry : others) {
        const QVariantMap row = entry.toMap();
        if (row.value(QStringLiteral("bundleId")).toString() != bundleId)
            continue;
        const bool move = row.value(QStringLiteral("action")).toString() == QLatin1String("Move here");
        assign(bundleId, row.value(QStringLiteral("name")).toString(), m_slug,
               move ? Verb::Move : Verb::Add);
        return;
    }
}

void StyleAppsModel::remove(const QString &bundleId) {
    const QString global = globalSlug();
    if (global.isEmpty() || m_slug == global)
        return;
    const QString key = styleAppKey(bundleId);
    const QList<App> apps = m_apps;
    for (const App &app : apps) {
        // SameAppIn: every record of this app in this voice goes back.
        if (app.slug != m_slug || styleAppKey(app.bundleId) != key
            || (app.suggested && app.bundleId.compare(bundleId, Qt::CaseInsensitive) != 0))
            continue;
        assign(app.bundleId, nameOf(app.bundleId, app.name), global, Verb::Remove);
    }
}

void StyleAppsModel::chooseFile(const QString &path) {
    const auto app = styleChosenApp(path, m_installed);
    if (!app) {
        emit notice(QStringLiteral("We couldn't add ")
                    + styleAppFallbackName(QFileInfo(path).completeBaseName()) + QLatin1Char('.'));
        return;
    }
    const QString global = globalSlug();
    bool move = false;
    for (const App &record : std::as_const(m_apps)) {
        if (record.bundleId.compare(app->id, Qt::CaseInsensitive) == 0)
            move = !record.suggested && record.slug != m_slug && record.slug != global
                   && record.slug != QLatin1String("global");
    }
    assign(app->id, app->name, m_slug, move ? Verb::Move : Verb::Add);
}

void StyleAppsModel::clearError() {
    if (m_error.isEmpty())
        return;
    m_errorId.clear();
    m_error.clear();
    emit changed();
}

void StyleAppsModel::assigned(const QString &bundleId, const QString &personaSlug) {
    const auto found = m_pending.constFind(bundleId.toLower());
    if (found == m_pending.constEnd())
        return;
    const Pending pending = *found;
    m_pending.erase(found);
    const QString slug = personaSlugOf(personaSlug);
    setPinned(bundleId, slug == QLatin1String("global") && pending.verb != Verb::Remove);
    auto app = std::find_if(m_apps.begin(), m_apps.end(), [&bundleId](const App &candidate) {
        return candidate.bundleId.compare(bundleId, Qt::CaseInsensitive) == 0;
    });
    if (app == m_apps.end()) {
        App fresh;
        fresh.bundleId = bundleId;
        fresh.name = pending.name;
        app = m_apps.insert(m_apps.end(), fresh);
    }
    app->slug = slug;
    app->placement = QStringLiteral("assigned");
    app->suggested = false;
    emit changed();
    if (m_hasRules)
        emit refreshNeeded();
}

void StyleAppsModel::assignFailed(const QString &bundleId, int status, const QByteArray &body,
                                  bool offline) {
    const auto found = m_pending.constFind(bundleId.toLower());
    if (found == m_pending.constEnd())
        return;
    const Pending pending = *found;
    m_pending.erase(found);
    const QString name = pending.name.isEmpty() ? QStringLiteral("this app") : pending.name;
    const QJsonObject object = QJsonDocument::fromJson(body).object();
    bool refresh = true;
    if (status == 409
        && object.value(QStringLiteral("error")).toString()
               == QLatin1String("app_assignment_changed")) {
        const QString slug = object.value(QStringLiteral("owner_slug")).toString().trimmed();
        const QJsonObject owner = slug.isEmpty() ? QJsonObject() : persona(personaSlugOf(slug));
        QString where = QStringLiteral("it changed on another device");
        if (!owner.isEmpty()) {
            const QString voice =
                styleVoice(owner.value(QStringLiteral("display_name")).toString(),
                           owner.value(QStringLiteral("is_global")).toBool());
            where = QStringLiteral("it was moved to \"") + styleVoiceTitle(voice).toLower()
                    + QStringLiteral("\" on another device");
        }
        m_error = QStringLiteral("We couldn't move ") + name + QStringLiteral(" because ") + where
                  + QStringLiteral(". We refreshed your styles, so try again.");
    } else {
        const StyleFailure failure = styleFailureKind(status, body, offline);
        refresh = styleFailureOwesRead(failure);
        const QString verb = pending.verb == Verb::Add ? QStringLiteral("add")
                                                       : QStringLiteral("move");
        m_error = styleFailureMessage(failure, QStringLiteral("We couldn't ") + verb
                                                   + QLatin1Char(' ') + name + QLatin1Char('.'));
    }
    m_errorId = pending.rowId;
    emit changed();
    if (refresh)
        emit refreshNeeded();
}

} // namespace Kivi
