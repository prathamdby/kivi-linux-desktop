#pragma once

#include "core/types.h"

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct SettingsPaneInfo {
    QString id;
    Message title;
    bool resettable = false;
};

struct SettingsGroup {
    Message title;
    bool titled = true;
    QVector<SettingsPaneInfo> panes;
};

struct SettingsConfirm {
    bool confirming = false;
    Message action;
    Message confirm;
    Message tooltip;
    int disarmMs = 0;
};

// Groups, panes, titles, the narrow list-and-detail layout, and Reset's confirm step.
class SettingsPanes {
public:
    static constexpr int narrowWidth = 760;

    static QVector<SettingsGroup> groups();
    static QString normalize(const QString &storedId);
    static Message title(const QString &id);
    static bool narrow(int width);
    static SettingsConfirm reset(bool confirming);

private:
    SettingsPanes() = delete;
};

QVariantMap settingsPaneMap(const SettingsPaneInfo &pane);

} // namespace kivi::ui
