#include "ui/models/settingspanes.h"

#include "core/timings.h"
#include "ui/models/text.h"

#include <QString>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

SettingsPaneInfo pane(const char *id, const char *title) {
    return {QString::fromUtf8(id), Message{title, {}, {}}};
}

SettingsGroup kiviGroup() {
    SettingsGroup group{
        Message{QT_TRANSLATE_NOOP("Kivi", "Kivi"), {}, {}},
        true,
        {
            pane("general", QT_TRANSLATE_NOOP("Kivi", "General")),
            pane("shortcuts", QT_TRANSLATE_NOOP("Kivi", "Shortcuts")),
            pane("orb", QT_TRANSLATE_NOOP("Kivi", "The orb")),
            pane("microphone", QT_TRANSLATE_NOOP("Kivi", "Microphone")),
            pane("permissions", QT_TRANSLATE_NOOP("Kivi", "Permissions")),
        },
    };
    for (SettingsPaneInfo &item : group.panes)
        item.resettable = true;
    return group;
}

SettingsGroup youGroup() {
    return {
        Message{QT_TRANSLATE_NOOP("Kivi", "You"), {}, {}},
        true,
        {
            pane("privacy", QT_TRANSLATE_NOOP("Kivi", "Privacy & data")),
            pane("plan", QT_TRANSLATE_NOOP("Kivi", "Plan & billing")),
            pane("account", QT_TRANSLATE_NOOP("Kivi", "Account")),
        },
    };
}

SettingsGroup appGroup() {
    return {{}, false, {pane("about", QT_TRANSLATE_NOOP("Kivi", "About"))}};
}

} // namespace

QVector<SettingsGroup> SettingsPanes::groups() {
    return {kiviGroup(), youGroup(), appGroup()};
}

QString SettingsPanes::normalize(const QString &storedId) {
    if (storedId == u"dataPrivacy"_s)
        return u"privacy"_s;
    if (storedId == u"system"_s)
        return u"microphone"_s;
    if (storedId == u"advanced"_s)
        return u"about"_s;
    if (storedId == u"org"_s)
        return u"plan"_s;
    return storedId;
}

Message SettingsPanes::title(const QString &id) {
    const QString wanted = normalize(id);
    for (const SettingsGroup &group : groups()) {
        for (const SettingsPaneInfo &item : group.panes) {
            if (item.id == wanted)
                return item.title;
        }
    }
    return {};
}

bool SettingsPanes::narrow(int width) {
    return width < narrowWidth;
}

SettingsConfirm SettingsPanes::reset(bool confirming) {
    return {
        confirming,
        Message{QT_TRANSLATE_NOOP("Kivi", "Reset"), {}, {}},
        Message{QT_TRANSLATE_NOOP("Kivi", "Confirm reset"), {}, {}},
        Message{QT_TRANSLATE_NOOP("Kivi", "Reset this page to defaults"), {}, {}},
        Kivi::kTimings.ui.confirmDisarm,
    };
}

QVariantMap settingsPaneMap(const SettingsPaneInfo &pane) {
    return {{u"id"_s, pane.id}, {u"title"_s, shown(pane.title)}, {u"resettable"_s, pane.resettable}};
}

} // namespace kivi::ui
