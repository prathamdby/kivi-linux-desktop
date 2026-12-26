#include "ui/models/styleappcard.h"

#include "ui/models/appnames.h"
#include "ui/models/styleapplist.h"
#include "ui/models/text.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

QString keyOf(const QString &appId) {
    return appId.toLower();
}

} // namespace

StyleAppCard::StyleAppCard(const Kivi::Timings &timings, QObject *parent) : QObject(parent) {
    m_undoWindow.setSingleShot(true);
    m_undoWindow.setInterval(timings.ui.styleResetUndo);
    connect(&m_undoWindow, &QTimer::timeout, this, [this] {
        m_undoAvailable = false;
        emit undoClosed();
    });
}

void StyleAppCard::open(const QString &appId) {
    if (keyOf(appId) != keyOf(m_openApp))
        dismissNotice();
    m_openApp = appId;
}

QVariantMap StyleAppCard::map(const StyleAppRecords &records, const QList<kivi::desktop::StyleInstalledApp> &installed,
                              bool fresh) const {
    if (m_openApp.isEmpty())
        return {};
    const auto app = records.find(m_openApp);
    if (!app) {
        return {{u"missing"_s, true},
                {u"title"_s, styleAppName({}, {}, m_openApp)},
                {u"message"_s, shown({QT_TRANSLATE_NOOP(
                                   "Kivi", "This app isn’t in your styles any more. Close this and pick it again.")})}};
    }
    const QString key = keyOf(app->id);
    const StyleVoice voice = records.voiceOf(app->slug);
    const QString title = styleAppDisplayName(*app, installed);
    const bool notice = keyOf(m_noticeApp) == key;
    const auto *found = styleInstalledFor(installed, app->id);
    QString note;
    if (notice)
        note = shown({QT_TRANSLATE_NOOP("Kivi", "%1 now uses %2 settings."), {title, styleVoiceInSentence(voice)}});
    else if (app->ownStyle)
        note = shown({QT_TRANSLATE_NOOP("Kivi", "%1 has its own settings."), {title}});
    const QString reset = shown({QT_TRANSLATE_NOOP("Kivi", "Reset to %1 settings"), {styleVoiceInSentence(voice)}});
    return {{u"id"_s, app->id},
            {u"title"_s, title},
            {u"icon"_s, found ? found->icon : QString()},
            {u"voice"_s, styleVoiceKey(voice)},
            {u"personaSlug"_s, app->slug},
            {u"backName"_s, styleBackName(voice)},
            {u"voiceTitle"_s, styleVoiceTitle(voice)},
            {u"tone"_s, styleToneKey(styleToneOfCard(shownCard(records, *app)))},
            {u"voiceTone"_s, styleToneKey(styleToneOfCard(records.cardOf(app->slug)))},
            {u"canWrite"_s, fresh},
            {u"note"_s, note},
            {u"resetLabel"_s, !notice && app->ownStyle ? reset : QString()},
            {u"undoAvailable"_s, notice && m_undoAvailable},
            {u"busy"_s, m_busy.contains(key)},
            {u"toneError"_s, m_toneErrors.value(key)},
            {u"error"_s, m_resetErrors.value(key)}};
}

QString StyleAppCard::shownCard(const StyleAppRecords &records, const StyleAppRecord &app) const {
    const QStringList asked = m_tones.value(keyOf(app.id));
    if (!asked.isEmpty())
        return asked.constLast();
    return app.card.isEmpty() ? records.cardOf(app.slug) : app.card;
}

void StyleAppCard::toneSent(const QString &appId, const QString &card) {
    m_toneErrors.remove(keyOf(appId));
    m_tones[keyOf(appId)].append(card);
}

QString StyleAppCard::toneAnswered(const QString &appId) {
    const auto found = m_tones.find(keyOf(appId));
    if (found == m_tones.end())
        return {};
    const QString card = found->takeFirst();
    if (found->isEmpty())
        m_tones.erase(found);
    return card;
}

bool StyleAppCard::toneWaiting(const QString &appId) const {
    return m_tones.contains(keyOf(appId));
}

void StyleAppCard::toneFailed(const QString &appId, const QString &error) {
    m_toneErrors.insert(keyOf(appId), error);
}

bool StyleAppCard::begin(const QString &appId) {
    if (busy(appId))
        return false;
    m_resetErrors.remove(keyOf(appId));
    m_busy.insert(keyOf(appId), true);
    return true;
}

bool StyleAppCard::busy(const QString &appId) const {
    return m_busy.contains(keyOf(appId));
}

bool StyleAppCard::end(const QString &appId) {
    return m_busy.take(keyOf(appId));
}

void StyleAppCard::resetFailed(const QString &appId, const QString &error) {
    m_resetErrors.insert(keyOf(appId), error);
}

void StyleAppCard::showNotice(const QString &appId, bool undoAvailable) {
    m_noticeApp = appId;
    m_undoAvailable = undoAvailable;
    if (undoAvailable)
        m_undoWindow.start();
    else
        m_undoWindow.stop();
}

void StyleAppCard::dismissNotice() {
    for (bool &wanted : m_busy)
        wanted = false;
    m_noticeApp.clear();
    closeUndo();
}

void StyleAppCard::closeUndo() {
    m_undoAvailable = false;
    m_undoWindow.stop();
}

void StyleAppCard::clearErrors() {
    m_toneErrors.clear();
    m_resetErrors.clear();
}

} // namespace kivi::ui
