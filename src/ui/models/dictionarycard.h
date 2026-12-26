#pragma once

#include "core/types.h"

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <optional>

namespace kivi::ui {

struct DictionaryWord {
    QString id;
    QString text;
    QString heard; // wrong forms, comma separated
    bool learned = false;
    std::optional<QDateTime> createdAtUtc;
};

// Seeded is a dictionary of three words or fewer with nothing newly learned.
enum class DictionaryCardMode { Empty, Seeded, New, Recent };

// A struck-through wrong form, an arrow and the word as Kivi writes it.
struct DictionaryFix {
    QString heard;
    QString word;
    Message tip;
};

struct DictionaryCardCopy {
    DictionaryCardMode mode = DictionaryCardMode::Empty;
    Message label;
    Message headline;
    Message unit;
    Message line;
    QVector<DictionaryFix> fixes;
    QStringList chips;
    Message foot;
    bool adds = false; // the foot button adds a word
};

// The dictionary quick card. Words come from the memory forest; the card does not edit them.
class DictionaryCard {
public:
    static QVector<DictionaryWord> words(const QJsonObject &forest);
    static DictionaryCardCopy copy(const QVector<DictionaryWord> &words, const QDateTime &nowLocal, bool firstDay);

private:
    DictionaryCard() = delete;
};

QVariantMap dictionaryCardMap(const DictionaryCardCopy &card);

} // namespace kivi::ui
