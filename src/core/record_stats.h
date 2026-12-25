#pragma once

#include "core/record_recent.h"

#include <QDateTime>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <optional>

namespace Kivi {

struct RecordStatSlide {
    enum class Kind { Today, Saved, TopApp, AllTime };

    Kind kind = Kind::Today;
    QString figure;
    std::optional<QString> unit;
    std::optional<QString> line;
    std::optional<QString> comparison;
    bool onThisPc = false;

    QString label() const;
    bool shareable() const;
    QString rawName() const;
    QString art(bool night) const;
    QVariantMap toVariantMap() const;
};

struct RecordLadder {
    struct Rung {
        QString id;
        QString title;
        int words = 0;
        int audioMinutes = 0;
        QString one;
        QString plural;
        bool famous = false;
    };
    struct Pick {
        Rung rung;
        double multiple = 1.0;
        QString big;
    };

    static const QVector<Rung> &ladder();
    static std::optional<Pick> pickFor(qint64 words);
    static std::optional<Pick> pickFor(qint64 words, const QVector<Rung> &custom);
    static QString multiple(double n);
};

struct RecordStats {
    struct AppWords {
        QString app;
        int words = 0;
        int takes = 0;
    };
    struct Day {
        int takes = 0;
        int words = 0;
        QVector<AppWords> apps;
        std::optional<qint64> lifetime;
        bool hasEverTaken = false;
        double seconds = 0.0;
        bool durationsKnown = false;
    };
    struct Stored {
        qint64 words = 0;
        bool hasWords = false;
    };
    struct Minutes {
        QString figure;
        QString unit;
    };

    static constexpr double TypingWpm = 51.56;

    static QString counting();
    static int words(const QString &text);
    static Day compute(const QVector<RecordHistoryTake> &all,
                       const QDateTime &nowLocal,
                       const RecordHomeConversations &conversations = {},
                       const std::optional<Stored> &lifetime = std::nullopt);
    static Minutes minutes(int minutesValue);
    static QVector<RecordStatSlide> slides(const Day &day, bool historyWhole = false);
    static QVariantList slidesVariant(const QVector<RecordStatSlide> &slides);
    static QVariantMap dayVariant(const Day &day);
};

} // namespace Kivi
