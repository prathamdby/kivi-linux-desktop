#pragma once

#include "core/types.h"
#include "ui/models/takestats.h"

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct StatSlide {
    QString id; // today, saved, topApp, allTime
    Message label;
    Message figure;
    Message unit;
    Message caption;
    bool firstDay = false; // the caption names the dictation key, beside "How it works"
};

// The four slides and their sentences. No statistics artwork.
class StatSlides {
public:
    // dictateKey is the chord as Settings shows it, empty when there is none.
    static QVector<StatSlide> slides(const DayStats &day, bool historyWhole = false, const QString &dictateKey = {});

private:
    StatSlides() = delete;
};

QVariantMap statSlideMap(const StatSlide &slide);

} // namespace kivi::ui
