#include "ui/models/styleapprecords.h"

#include "core/style_names.h"
#include "ui/models/appnames.h"
#include "ui/models/styleplace.h"
#include "ui/models/text.h"

#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

StyleAppRecord recordFrom(const QJsonObject &object) {
    StyleAppRecord app;
    app.id = object.value(u"bundle_id"_s).toString();
    app.name = object.value(u"name"_s).toString().trimmed();
    app.slug = Kivi::normalizeStylePersonaSlug(object.value(u"persona_slug"_s).toString());
    const QString placement = object.value(u"placement"_s).toString(u"assigned"_s);
    app.placement = placement == u"assigned"_s    ? StylePlacement::Assigned
                    : placement == u"suggested"_s ? StylePlacement::Suggested
                                                  : StylePlacement::Other;
    const QJsonValue own = object.value(u"override"_s);
    if (own.isObject())
        app.card = Kivi::normalizeStyleCard(own.toObject().value(u"card"_s).toString());
    const QJsonValue rules = object.value(u"rules"_s);
    app.ownRules = rules.isArray() ? !readStyleRules(rules).value_or(QVector<StyleRule>()).isEmpty()
                                   : !own.toObject().value(u"rules_raw"_s).toString().trimmed().isEmpty();
    app.exclusions = !object.value(u"excluded_rule_ids"_s).toArray().isEmpty();
    app.ownStyle = own.isObject() || !rules.toArray().isEmpty() || app.exclusions;
    app.lastSeen = QDateTime::fromString(object.value(u"last_seen_at"_s).toString(), Qt::ISODateWithMs);
    app.useCount = object.value(u"use_count"_s).toInteger();
    return app;
}

bool sameId(const QString &a, const QString &b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

} // namespace

bool StyleAppRecords::hasRules() const {
    return m_page.contains(u"everywhere"_s);
}

QVector<StyleAppRecord> StyleAppRecords::all() const {
    QVector<StyleAppRecord> apps;
    for (const QJsonValue &entry : m_page.value(u"apps"_s).toArray()) {
        const StyleAppRecord app = recordFrom(entry.toObject());
        if (!app.id.trimmed().isEmpty() && !kivi::desktop::styleAppIsKivi(app.id))
            apps.append(app);
    }
    return apps;
}

std::optional<StyleAppRecord> StyleAppRecords::find(const QString &id) const {
    for (const StyleAppRecord &app : all()) {
        if (sameId(app.id, id))
            return app;
    }
    return std::nullopt;
}

QString StyleAppRecords::globalSlug() const {
    for (const QJsonValue &entry : m_page.value(u"personas"_s).toArray()) {
        const QJsonObject object = entry.toObject();
        const QString slug = Kivi::normalizeStylePersonaSlug(object.value(u"slug"_s).toString());
        if (object.value(u"is_global"_s).toBool(slug == u"global"_s))
            return slug;
    }
    return {};
}

QJsonObject StyleAppRecords::persona(const QString &slug) const {
    for (const QJsonValue &entry : m_page.value(u"personas"_s).toArray()) {
        const QJsonObject object = entry.toObject();
        if (Kivi::normalizeStylePersonaSlug(object.value(u"slug"_s).toString()) == slug)
            return object;
    }
    return {};
}

bool StyleAppRecords::hasPersona(const QString &slug) const {
    return !persona(slug).isEmpty();
}

StyleVoice StyleAppRecords::voiceOf(const QString &slug) const {
    return StyleVoices::ofPersona(persona(slug));
}

QString StyleAppRecords::cardOf(const QString &slug) const {
    return Kivi::normalizeStyleCard(persona(slug).value(u"active_card"_s).toString());
}

Message StyleAppRecords::ownNote(const StyleAppRecord &app) const {
    if (!app.ownStyle)
        return {};
    const bool tone = !app.card.isEmpty() && app.card != cardOf(app.slug);
    const char *note = nullptr;
    if (tone) {
        note = app.ownRules ? QT_TRANSLATE_NOOP("Kivi", "Has its own tone and custom rules")
                            : QT_TRANSLATE_NOOP("Kivi", "Has its own tone");
    } else {
        note = app.ownRules ? QT_TRANSLATE_NOOP("Kivi", "Has its own custom rules")
                            : QT_TRANSLATE_NOOP("Kivi", "Has its own settings");
    }
    if (!app.exclusions)
        return {note};
    if (app.card.isEmpty() && !app.ownRules)
        return {QT_TRANSLATE_NOOP("Kivi", "Has inherited rules switched off")};
    return {QT_TRANSLATE_NOOP("Kivi", "%1; some inherited rules are switched off"), {shown(Message{note})}};
}

template <typename Change>
bool StyleAppRecords::change(const QString &id, const Change &change) {
    QJsonArray apps = m_page.value(u"apps"_s).toArray();
    bool found = false;
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject app = apps.at(i).toObject();
        if (!sameId(app.value(u"bundle_id"_s).toString(), id))
            continue;
        change(app);
        apps.replace(i, app);
        found = true;
    }
    if (found)
        m_page.insert(u"apps"_s, apps);
    return found;
}

void StyleAppRecords::place(const QString &id, const QString &name, const QString &slug) {
    const auto placed = [&slug](QJsonObject &app) {
        app.insert(u"persona_slug"_s, slug);
        app.insert(u"placement"_s, u"assigned"_s);
    };
    if (change(id, placed))
        return;
    QJsonObject app{{u"bundle_id"_s, id}, {u"name"_s, name}};
    placed(app);
    QJsonArray apps = m_page.value(u"apps"_s).toArray();
    apps.append(app);
    m_page.insert(u"apps"_s, apps);
}

void StyleAppRecords::setCard(const QString &id, const QString &card) {
    change(id, [&card](QJsonObject &app) {
        QJsonObject own = app.value(u"override"_s).toObject();
        own.insert(u"card"_s, card);
        app.insert(u"override"_s, own);
    });
}

void StyleAppRecords::clearOwnStyle(const QString &id) {
    change(id, [](QJsonObject &app) {
        app.remove(u"override"_s);
        app.remove(u"excluded_rule_ids"_s);
        if (app.contains(u"rules"_s))
            app.insert(u"rules"_s, QJsonArray());
    });
}

const kivi::desktop::StyleInstalledApp *styleInstalledFor(const QList<kivi::desktop::StyleInstalledApp> &installed,
                                                          const QString &id) {
    const QString key = kivi::desktop::styleAppKey(id);
    for (const kivi::desktop::StyleInstalledApp &app : installed) {
        if (kivi::desktop::styleAppKey(app.id) == key)
            return &app;
    }
    return nullptr;
}

QString styleAppDisplayName(const StyleAppRecord &app, const QList<kivi::desktop::StyleInstalledApp> &installed) {
    const auto *found = styleInstalledFor(installed, app.id);
    return styleAppName(found ? found->name : QString(), app.name, app.id);
}

QString styleAppName(const QString &installed, const QString &saved, const QString &id) {
    QString name = appName({installed, saved, id});
    if (installed.trimmed().isEmpty() && saved.trimmed().isEmpty())
        name.front() = name.front().toUpper();
    return name;
}

Message styleUnnamedApp() {
    return {QT_TRANSLATE_NOOP("Kivi", "this app"), {}, {}};
}

} // namespace kivi::ui
