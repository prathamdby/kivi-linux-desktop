#pragma once

#include "core/types.h"
#include "ui/models/recentlayout.h"

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct StyleTakeMark {
    QString takeId;
    QString appKey;
    QString personaSlug;
    QString preset;
};

struct StylesCardApp {
    QString id;
    QString name;
};

struct StylesCardRow {
    QString id;
    Message title;
    int slot = 0; // its colour
    QVector<StylesCardApp> apps; // most used first
    int takes = 0;
    int percent = 0;
};

struct StylesExample {
    QString appId;
    QString app;
    Message text;
};

struct StylesCardCopy {
    bool loaded = false;
    bool spokeToday = false;
    Message label;
    Message headline;
    Message unit;
    Message line;
    Message foot;
    QVector<StylesCardRow> rows;
    QVector<StylesExample> examples;
};

// The styles quick card on Record. It does not edit styles.
class StylesCard {
public:
    // The marks that belong to one of today's takes.
    static QVector<StyleTakeMark> today(const QVector<StyleTakeMark> &marks, const QVector<RecentFinished> &takes,
                                        const QDateTime &nowLocal);
    static StylesCardCopy copy(const QJsonObject &snapshot, const QVector<StyleTakeMark> &tracked);

private:
    StylesCard() = delete;
};

QVariantMap stylesCardMap(const StylesCardCopy &card);

} // namespace kivi::ui
