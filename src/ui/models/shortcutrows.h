#pragma once

#include <QString>
#include <QVariantMap>

namespace kivi::ui {

struct ShortcutRow {
    QString id;
    QString trigger;
    QString replacement;
    bool active = true;
    bool imported = false;
};

// What the row shows for a search and what a screen reader says. The shown texts come in
// segments, each marked when the search matched it.
QVariantMap shortcutRowMap(const ShortcutRow &row, int number, const QString &query);

} // namespace kivi::ui
