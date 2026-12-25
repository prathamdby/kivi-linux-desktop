#pragma once

#include "core/types.h"

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct SettingsHit {
    QString paneId;
    QString rowId;
    Message title;
    Message detail;
};

// The searchable rows, and what a query finds. An empty query finds nothing.
class SettingsSearch {
public:
    // The pill orb has one size, so it has no Size row.
    static QVector<SettingsHit> find(const QString &query, bool pillOrb = false);
    static Message noMatch(const QString &query);

private:
    SettingsSearch() = delete;
};

QVariantMap settingsHitMap(const SettingsHit &hit);

} // namespace kivi::ui
