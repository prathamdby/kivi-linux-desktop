#include "ui/models/settingssearch.h"

#include "ui/models/settingspanes.h"
#include "ui/models/text.h"

#include <QString>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kHitLimit = 9;

struct Row {
    const char *paneId;
    const char *rowId;
    const char *title;
    const char *section;
    const char *keywords;
};

const Row kRows[] = {
    {"general", "appearance", QT_TRANSLATE_NOOP("Kivi", "Appearance"), QT_TRANSLATE_NOOP("Kivi", "Appearance"),
     "light dark system theme colour scheme color scheme"},
    {"general", "open_at_restart", QT_TRANSLATE_NOOP("Kivi", "Open at restart"),
     QT_TRANSLATE_NOOP("Kivi", "Behavior"), "startup login launch start up reboot automatically"},
    {"general", "inactivity_timeout", QT_TRANSLATE_NOOP("Kivi", "Inactivity timeout"),
     QT_TRANSLATE_NOOP("Kivi", "Behavior"), "idle idle timeout auto close session silence minutes"},
    {"general", "reduce_animation", QT_TRANSLATE_NOOP("Kivi", "Reduce animation"),
     QT_TRANSLATE_NOOP("Kivi", "Behavior"), "motion reduce motion snappy decorative"},
    {"general", "welcome_demo", QT_TRANSLATE_NOOP("Kivi", "Welcome demo"),
     QT_TRANSLATE_NOOP("Kivi", "Getting started"), "replay onboarding walkthrough tour first run"},
    {"shortcuts", "kivi_key", QT_TRANSLATE_NOOP("Kivi", "Kivi key"), QT_TRANSLATE_NOOP("Kivi", "The Kivi key"),
     "dictation dictate shortcut hotkey hold talk"},
    {"shortcuts", "hey_kivi_key", QT_TRANSLATE_NOOP("Kivi", "“Hey Kivi” mode"),
     QT_TRANSLATE_NOOP("Kivi", "The Kivi key"),
     "hey kivi hey kivi key voice edit edit ask experimental shortcut combination conflict bindings"},
    {"shortcuts", "cancel_take", QT_TRANSLATE_NOOP("Kivi", "Cancel take"),
     QT_TRANSLATE_NOOP("Kivi", "The Kivi key"), "esc escape discard double tap"},
    {"shortcuts", "use_esc_to_cancel", QT_TRANSLATE_NOOP("Kivi", "Use esc to cancel"),
     QT_TRANSLATE_NOOP("Kivi", "The Kivi key"), "esc escape turn off esc vim"},
    {"shortcuts", "paste_last_content", QT_TRANSLATE_NOOP("Kivi", "Paste last content"),
     QT_TRANSLATE_NOOP("Kivi", "Text"), "clipboard paste reinsert re-insert hotkey"},
    {"orb", "position", QT_TRANSLATE_NOOP("Kivi", "Position"), QT_TRANSLATE_NOOP("Kivi", "Preview"),
     "placement dock top bottom drag screen"},
    {"orb", "pixel", QT_TRANSLATE_NOOP("Kivi", "Pixel"), QT_TRANSLATE_NOOP("Kivi", "Look"),
     "look dots dotted pixel kiwi mark default"},
    {"orb", "pill", QT_TRANSLATE_NOOP("Kivi", "Pill"), QT_TRANSLATE_NOOP("Kivi", "Look"), "look pill slim bar rest"},
    {"orb", "size", QT_TRANSLATE_NOOP("Kivi", "Size"), QT_TRANSLATE_NOOP("Kivi", "Shape & place"), "normal full mini"},
    {"orb", "show_the_orb", QT_TRANSLATE_NOOP("Kivi", "Show the orb"),
     QT_TRANSLATE_NOOP("Kivi", "Shape & place"),
     "visible hide float orb visibility always never while talking auto hide when dictating not in use"},
    {"orb", "paste_visibility_box", QT_TRANSLATE_NOOP("Kivi", "Paste visibility · orb box"),
     QT_TRANSLATE_NOOP("Kivi", "Shape & place"), "paste recovery unconfirmed transcript box copy box open visibility"},
    {"orb", "movable", QT_TRANSLATE_NOOP("Kivi", "Free to drag"), QT_TRANSLATE_NOOP("Kivi", "Shape & place"),
     "dock movable pin fixed"},
    {"orb", "tooltips", QT_TRANSLATE_NOOP("Kivi", "Tooltips"), QT_TRANSLATE_NOOP("Kivi", "Feedback"),
     "hints hint pill tap hold to talk"},
    {"orb", "sounds", QT_TRANSLATE_NOOP("Kivi", "Sounds"), QT_TRANSLATE_NOOP("Kivi", "Feedback"),
     "earcons tones start stop audio cues"},
    {"microphone", "input_device", QT_TRANSLATE_NOOP("Kivi", "Input device"), QT_TRANSLATE_NOOP("Kivi", "Input"),
     "mic microphone audio system default headset"},
    {"microphone", "test_microphone", QT_TRANSLATE_NOOP("Kivi", "Test your mic"), QT_TRANSLATE_NOOP("Kivi", "Input"),
     "speak level meter test sound"},
    {"permissions", "microphone", QT_TRANSLATE_NOOP("Kivi", "Microphone"), nullptr,
     "privacy permissions access record audio granted"},
    {"permissions", "screen_context", QT_TRANSLATE_NOOP("Kivi", "Read nearby text"), nullptr,
     "accessibility screen context context spelling names"},
    {"privacy", "device_only", QT_TRANSLATE_NOOP("Kivi", "Keep my memory on this device only"),
     QT_TRANSLATE_NOOP("Kivi", "Your data"), "retention personalization local cloud sync server on device memory"},
    {"privacy", "incognito", QT_TRANSLATE_NOOP("Kivi", "Incognito"), QT_TRANSLATE_NOOP("Kivi", "Your data"),
     "eye private session history memory"},
    {"privacy", "delete_dictation_data", QT_TRANSLATE_NOOP("Kivi", "Delete my dictation data…"),
     QT_TRANSLATE_NOOP("Kivi", "Your data"), "delete deletion erase schedule cancel deletion"},
    {"privacy", "retry_failed_dictations", QT_TRANSLATE_NOOP("Kivi", "Retry failed dictations"),
     QT_TRANSLATE_NOOP("Kivi", "Your data"), "audio recovery retention encrypted take audio 24 hours retry"},
    {"privacy", "training_opt_out", QT_TRANSLATE_NOOP("Kivi", "Don't use dictation data to train AI models"),
     QT_TRANSLATE_NOOP("Kivi", "Organization policy"), "training opt out models org privacy"},
    {"privacy", "zero_data_retention", QT_TRANSLATE_NOOP("Kivi", "Apply zero data retention"),
     QT_TRANSLATE_NOOP("Kivi", "Organization policy"), "zdr privacy enforce policy lock"},
    {"plan", "plan_billing", QT_TRANSLATE_NOOP("Kivi", "Plan & billing"), QT_TRANSLATE_NOOP("Kivi", "Usage"),
     "usage upgrade subscription license licence pro limit remaining dictations"},
    {"account", "profile", QT_TRANSLATE_NOOP("Kivi", "Profile"), nullptr,
     "name email avatar personal workspace account"},
    {"account", "sign_out", QT_TRANSLATE_NOOP("Kivi", "Sign out"), QT_TRANSLATE_NOOP("Kivi", "Session"),
     "log out leave session"},
    {"about", "kivi", QT_TRANSLATE_NOOP("Kivi", "Kivi"), nullptr,
     "app logo about help support contact logs report a problem bug not working"},
    {"about", "software_updates", QT_TRANSLATE_NOOP("Kivi", "Software updates"), nullptr,
     "version build check now release newer build update"},
    {"about", "social", QT_TRANSLATE_NOOP("Kivi", "Come talk to us"), QT_TRANSLATE_NOOP("Kivi", "Follow Kivi"),
     "x twitter heykiviai instagram social follow"},
    {"about", "privacy_policy", QT_TRANSLATE_NOOP("Kivi", "Privacy policy"), nullptr, "legal policy privacy policy"},
};

QString words(const char *text) {
    return text ? QString::fromUtf8(text) : QString();
}

// The English line and the shown one are matched apart, so a query may run from one field into the next.
bool matches(const Row &row, const QString &needle) {
    const Message pane = SettingsPanes::title(QString::fromUtf8(row.paneId));
    const QString english = QStringList{words(row.title), words(row.section), pane.english(), words(row.keywords)}
                                .join(u' ');
    const QString translated = QStringList{shown(Message{row.title, {}, {}}), shown(Message{row.section, {}, {}}),
                                           shown(pane), words(row.keywords)}
                                   .join(u' ');
    return english.contains(needle, Qt::CaseInsensitive) || translated.contains(needle, Qt::CaseInsensitive);
}

} // namespace

QVector<SettingsHit> SettingsSearch::find(const QString &query, bool pillOrb) {
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return {};
    QVector<SettingsHit> hits;
    for (const Row &row : kRows) {
        if ((pillOrb && qstrcmp(row.rowId, "size") == 0) || !matches(row, needle))
            continue;
        hits.append(SettingsHit{QString::fromUtf8(row.paneId), QString::fromUtf8(row.rowId),
                                Message{row.title, {}, {}},
                                row.section ? Message{row.section, {}, {}} : Message{}});
        if (hits.size() == kHitLimit)
            break;
    }
    return hits;
}

Message SettingsSearch::noMatch(const QString &query) {
    return {QT_TRANSLATE_NOOP("Kivi", "No settings match “%1”"), {query.trimmed()}, {}};
}

QVariantMap settingsHitMap(const SettingsHit &hit) {
    const QString pane = shown(SettingsPanes::title(hit.paneId));
    const QString section = shown(hit.detail);
    const QString detail = section.isEmpty()
                               ? pane
                               : shown(Message{QT_TRANSLATE_NOOP("Kivi", "%1 · %2"), {pane, section}, {}});
    const QString title = shown(hit.title);
    return {{u"paneId"_s, hit.paneId},
            {u"rowId"_s, hit.rowId},
            {u"title"_s, title},
            {u"detail"_s, detail},
            {u"name"_s, shown(Message{QT_TRANSLATE_NOOP("Kivi", "%1, %2"), {title, detail}, {}})}};
}

} // namespace kivi::ui
