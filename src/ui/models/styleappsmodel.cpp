#include "ui/models/styleappsmodel.h"

#include "core/style_names.h"
#include "ui/models/appnames.h"
#include "ui/models/stylefailure.h"
#include "ui/models/text.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

Message couldNotAdd(const QString &name) {
    return {QT_TRANSLATE_NOOP("Kivi", "We couldn't add %1."), {name}};
}

// The error code in a server reply, lower case; empty when it has none.
QString codeOf(const QString &serverText) {
    const QJsonObject body = QJsonDocument::fromJson(serverText.toUtf8()).object();
    return body.value(u"error"_s).toString().trimmed().toLower();
}

// Whether the failure means the styles shown here are out of date. A server
// problem leaves them be, unlike after a save of rules.
bool owesRead(int status, const QString &serverText) {
    if (status == 404)
        return StyleFailure::rulesOweRead(status, serverText);
    return status >= 400 && status < 500 && status != 401 && status != 408 && status != 429;
}

} // namespace

StyleAppsModel::StyleAppsModel(QString pinPath, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_pins(std::move(pinPath)), m_card(timings) {
    connect(&m_card, &StyleAppCard::undoClosed, this, &StyleAppsModel::changed);
}

QVariantMap StyleAppsModel::panel() const {
    const StyleVoice voice = m_records.voiceOf(m_voice);
    const QString title = styleVoiceTitle(voice);
    const bool searching = !m_query.trimmed().isEmpty();
    QString noMatch;
    if (searching && m_added.isEmpty() && m_other.isEmpty())
        noMatch = shown({QT_TRANSLATE_NOOP("Kivi", "No apps match “%1”."), {m_query.trimmed()}});
    const Message others{searching ? QT_TRANSLATE_NOOP("Kivi", "Add from this PC")
                                   : QT_TRANSLATE_NOOP("Kivi", "On this PC")};
    return {{u"voiceTitle"_s, title},
            {u"backName"_s, styleBackName(voice)},
            {u"addedTitle"_s, shown(styleInVoice(title))},
            {u"addedCount"_s, int(m_added.size())},
            {u"othersTitle"_s, shown(others)},
            {u"othersCount"_s, int(m_other.size())},
            {u"noMatch"_s, noMatch},
            {u"chooseTitle"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Add to %1"), {title}})},
            {u"error"_s, m_failed.value(m_voice).sentence}};
}

QVariantMap StyleAppsModel::addChip(int hidden) const {
    const QString voice = styleVoiceInSentence(m_records.voiceOf(m_voice));
    if (hidden <= 0) {
        return {{u"label"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Add App")})},
                {u"tip"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Add an app")})},
                {u"name"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Add an app to %1"), {voice}})}};
    }
    return {{u"label"_s, QString(u'+' + grouped(hidden))},
            {u"tip"_s, shown({QT_TRANSLATE_NOOP("Kivi", "All %1 apps, and add more"), {voice}})},
            {u"name"_s, shown({QT_TRANSLATE_NOOP("Kivi", "%1 more apps. Show all and add apps"), {grouped(hidden)}})}};
}

void StyleAppsModel::setQuery(const QString &query) {
    if (query == m_query)
        return;
    m_query = query;
    publish();
}

void StyleAppsModel::setVoice(const QString &slug) {
    const QString normalized = Kivi::normalizeStylePersonaSlug(slug);
    if (normalized == m_voice)
        return;
    m_voice = normalized;
    m_card.dismissNotice();
    publish();
}

void StyleAppsModel::setOpenApp(const QString &appId) {
    if (appId == m_card.openApp())
        return;
    m_card.open(appId);
    emit changed();
}

void StyleAppsModel::setSnapshot(const QJsonObject &snapshot, bool fresh) {
    if (fresh && snapshot != m_records.page())
        m_card.clearErrors();
    m_records = StyleAppRecords(snapshot);
    m_fresh = fresh;
    publish();
}

void StyleAppsModel::setInstalled(const QList<kivi::desktop::StyleInstalledApp> &apps) {
    m_installed = apps;
    publish();
}

std::optional<StyleAppRow> StyleAppsModel::row(const QString &appId, bool added) const {
    for (const StyleAppRow &row : m_rows) {
        if (row.added == added && row.id.compare(appId, Qt::CaseInsensitive) == 0)
            return row;
    }
    return std::nullopt;
}

std::optional<QStringList> StyleAppsModel::begin(const QString &appId, const QString &name, const QString &target,
                                                 Verb verb) {
    const QString key = appId.toLower();
    if (!m_fresh || m_assigning.contains(key))
        return std::nullopt;
    const auto current = m_records.find(appId);
    const bool placed = current && current->placement != StylePlacement::Suggested;
    m_failed.remove(m_voice);
    m_assigning.insert(key, {m_voice, name, verb});
    return QStringList{current ? current->id : appId, target, placed ? current->slug : u"global"_s};
}

void StyleAppsModel::ask(const QList<QStringList> &assignments) {
    if (assignments.isEmpty())
        return;
    rebuild();
    const QPointer<StyleAppsModel> alive(this);
    for (const QStringList &assignment : assignments) {
        emit assignRequested(assignment.at(0), assignment.at(1), assignment.at(2));
        if (!alive)
            return;
    }
    emit changed();
}

void StyleAppsModel::assign(const QString &appId) {
    const auto offered = row(appId, false);
    if (!offered)
        return;
    const auto assignment = begin(offered->id, offered->name, m_voice, offered->move ? Verb::Move : Verb::Add);
    if (assignment)
        ask({*assignment});
}

void StyleAppsModel::remove(const QString &appId) {
    const auto shownRow = row(appId, true);
    if (!shownRow || shownRow->action.isEmpty())
        return;
    const QString key = kivi::desktop::styleAppKey(appId);
    const QString global = m_records.globalSlug();
    const QString panel = m_voice;
    QList<QStringList> assignments;
    for (const StyleAppRecord &app : m_records.all()) {
        const bool stray = app.placement == StylePlacement::Suggested
                           && app.id.compare(appId, Qt::CaseInsensitive) != 0;
        if (app.slug != panel || stray || kivi::desktop::styleAppKey(app.id) != key)
            continue;
        if (const auto assignment = begin(app.id, shownRow->name, global, Verb::Remove))
            assignments.append(*assignment);
    }
    ask(assignments);
}

void StyleAppsModel::chooseFile(const QString &path) {
    const auto app = kivi::desktop::styleChosenApp(path, m_installed);
    const QString fileName = styleAppName({}, {}, QFileInfo(path).completeBaseName());
    if (!app) {
        emit notice(shown(couldNotAdd(fileName)));
        return;
    }
    const auto record = m_records.find(app->id);
    const bool move = record && record->placement != StylePlacement::Suggested && record->slug != m_voice
                      && record->slug != u"global"_s && record->slug != m_records.globalSlug();
    const QString name = app->name.isEmpty() ? fileName : app->name;
    if (const auto assignment = begin(app->id, name, m_voice, move ? Verb::Move : Verb::Add))
        ask({*assignment});
}

void StyleAppsModel::assigned(const QString &appId, const QString &personaSlug) {
    const auto found = m_assigning.constFind(appId.toLower());
    if (found == m_assigning.constEnd())
        return;
    const Assigning sent = *found;
    m_assigning.erase(found);
    const QString slug = Kivi::normalizeStylePersonaSlug(personaSlug);
    // An app put under Other apps by hand stays listed there.
    if (slug == u"global"_s && sent.verb != Verb::Remove)
        m_pins.pin(appId);
    else
        m_pins.unpin(appId);
    m_records.place(appId, sent.name, slug);
    publish(m_records.hasRules());
}

void StyleAppsModel::assignFailed(const QString &appId, int status, const QString &serverText, bool offline) {
    const auto found = m_assigning.constFind(appId.toLower());
    if (found == m_assigning.constEnd())
        return;
    const Assigning sent = *found;
    m_assigning.erase(found);
    const bool moved = status == 409 && codeOf(serverText) == u"app_assignment_changed"_s;
    QString sentence;
    if (moved) {
        const QJsonObject body = QJsonDocument::fromJson(serverText.toUtf8()).object();
        const QString owner = body.value(u"owner_slug"_s).toString().trimmed();
        const QString slug = Kivi::normalizeStylePersonaSlug(owner);
        if (!owner.isEmpty() && m_records.hasPersona(slug)) {
            sentence = shown({QT_TRANSLATE_NOOP("Kivi", "We couldn't move %1 because it was moved to \"%2\" on "
                                                        "another device. We refreshed your styles, so try again."),
                              {sent.name, styleVoiceInSentence(m_records.voiceOf(slug))}});
        } else {
            sentence = shown({QT_TRANSLATE_NOOP("Kivi", "We couldn't move %1 because it changed on another device. "
                                                        "We refreshed your styles, so try again."),
                              {sent.name}});
        }
    } else {
        const Message action = sent.verb == Verb::Add
                                   ? couldNotAdd(sent.name)
                                   : Message{QT_TRANSLATE_NOOP("Kivi", "We couldn't move %1."), {sent.name}};
        sentence = shown(StyleFailure::from(status, serverText, offline, action));
    }
    m_failed.insert(sent.panel, {appId, sentence});
    publish(moved || owesRead(status, serverText));
}

void StyleAppsModel::clearError() {
    if (m_failed.remove(m_voice))
        publish();
}

void StyleAppsModel::setTone(const QString &appId, const QString &tone) {
    const auto app = m_records.find(appId);
    const QString card = styleCardForTone(tone);
    if (!m_fresh || !app || card.isEmpty() || card == m_card.shownCard(m_records, *app))
        return;
    m_card.toneSent(app->id, card);
    const QPointer<StyleAppsModel> alive(this);
    emit toneRequested(app->id, app->slug, card);
    if (alive)
        emit changed();
}

void StyleAppsModel::toneSaved(const QString &appId) {
    const QString card = m_card.toneAnswered(appId);
    if (card.isEmpty())
        return;
    m_records.setCard(appId, card);
    if (m_card.noticeApp().compare(appId, Qt::CaseInsensitive) == 0)
        m_card.dismissNotice();
    publish();
}

void StyleAppsModel::toneFailed(const QString &appId, int status, const QString &serverText, bool offline) {
    if (m_card.toneAnswered(appId).isEmpty())
        return;
    if (m_card.toneWaiting(appId))
        return;
    const Message action{
        QT_TRANSLATE_NOOP("Kivi", "We couldn't change the style, so your previous one is still on.")};
    m_card.toneFailed(appId, shown(StyleFailure::from(status, serverText, offline, action)));
    publish(owesRead(status, serverText));
}

void StyleAppsModel::reset(const QString &appId) {
    const auto app = m_records.find(appId);
    if (!m_fresh || !app || !app->ownStyle || !m_card.begin(app->id))
        return;
    const QPointer<StyleAppsModel> alive(this);
    emit resetRequested(app->id);
    if (alive)
        emit changed();
}

void StyleAppsModel::resetDone(const QString &appId, bool undoAvailable) {
    if (!m_card.busy(appId))
        return;
    if (m_card.end(appId))
        m_card.showNotice(appId, undoAvailable);
    m_records.clearOwnStyle(appId);
    publish(m_records.hasRules());
}

void StyleAppsModel::resetFailed(const QString &appId, int status, const QString &serverText, bool offline) {
    if (!m_card.busy(appId))
        return;
    m_card.end(appId);
    const auto app = m_records.find(appId);
    const auto *installed = styleInstalledFor(m_installed, appId);
    QString name = installed ? installed->name : app ? app->name : QString();
    if (name.isEmpty())
        name = shown(styleUnnamedApp());
    const Message action{QT_TRANSLATE_NOOP("Kivi", "We couldn't switch back, so %1 keeps its own style."), {name}};
    m_card.resetFailed(appId, shown(StyleFailure::from(status, serverText, offline, action)));
    publish(owesRead(status, serverText));
}

void StyleAppsModel::undoReset() {
    const QString appId = m_card.noticeApp();
    if (!m_card.undoAvailable() || !m_card.begin(appId))
        return;
    const QPointer<StyleAppsModel> alive(this);
    emit undoResetRequested(appId);
    if (alive)
        emit changed();
}

void StyleAppsModel::undoDone(const QString &appId) {
    if (!m_card.busy(appId))
        return;
    m_card.end(appId);
    m_card.dismissNotice();
    publish(true);
}

void StyleAppsModel::undoFailed(const QString &appId, int status, const QString &serverText, bool offline) {
    if (!m_card.busy(appId))
        return;
    m_card.end(appId);
    if (status == 410 || codeOf(serverText) == u"undo_expired"_s) {
        m_card.closeUndo();
        m_card.resetFailed(appId, shown({QT_TRANSLATE_NOOP("Kivi", "This can't be undone any more.")}));
        publish();
        return;
    }
    const Message action{QT_TRANSLATE_NOOP("Kivi", "We couldn't undo this reset. Try again.")};
    m_card.resetFailed(appId, shown(StyleFailure::from(status, serverText, offline, action)));
    publish(owesRead(status, serverText));
}

void StyleAppsModel::rebuild() {
    m_rows = StyleAppList::rows(m_records, m_installed, m_pins, m_voice);
    const StyleAppSplit split = StyleAppList::split(m_records.voiceOf(m_voice), m_rows, m_query);
    const Failed failed = m_failed.value(m_voice);
    const auto maps = [this, &failed](const QVector<StyleAppRow> &rows) {
        QVariantList list;
        for (const StyleAppRow &row : rows) {
            QVariantMap map = styleAppRowMap(row);
            map.insert(u"assigning"_s, m_assigning.contains(row.id.toLower()));
            map.insert(u"error"_s,
                       row.id.compare(failed.appId, Qt::CaseInsensitive) == 0 ? failed.sentence : QString());
            list.append(map);
        }
        return list;
    };
    m_added = maps(split.added);
    m_other = maps(split.other);
}

void StyleAppsModel::publish(bool refresh) {
    rebuild();
    const QPointer<StyleAppsModel> alive(this);
    emit changed();
    if (alive && refresh)
        emit refreshNeeded();
}

} // namespace kivi::ui
