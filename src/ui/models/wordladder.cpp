#include "ui/models/wordladder.h"

#include "ui/models/text.h"

#include <cmath>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

struct Rung {
    const char *id;
    int words;
    const char *many;
    bool famous;
};

constexpr qint64 kFewestWords = 100;
constexpr double kTenth = 9.95; // from here a multiple is shown whole

// Longest first. A multiple never rounds to exactly one, so only the plural is needed.
constexpr Rung kRungs[] = {
    {"hp-series", 1084000, QT_TRANSLATE_NOOP("Kivi", "whole Harry Potter series"), true},
    {"war-and-peace", 563000, QT_TRANSLATE_NOOP("Kivi", "War and Peaces"), true},
    {"lotr", 470000, QT_TRANSLATE_NOOP("Kivi", "Lord of the Rings trilogies"), true},
    {"hp5", 257000, QT_TRANSLATE_NOOP("Kivi", "Orders of the Phoenix"), false},
    {"hp4", 191000, QT_TRANSLATE_NOOP("Kivi", "Goblets of Fire"), false},
    {"pride-prejudice", 122000, QT_TRANSLATE_NOOP("Kivi", "Pride and Prejudices"), false},
    {"hobbit", 95000, QT_TRANSLATE_NOOP("Kivi", "Hobbits"), true},
    {"hp1", 77000, QT_TRANSLATE_NOOP("Kivi", "Harry Potters"), true},
    {"gatsby", 48000, QT_TRANSLATE_NOOP("Kivi", "Great Gatsbys"), true},
    {"christmas-carol", 28500, QT_TRANSLATE_NOOP("Kivi", "Christmas Carols"), false},
    {"gitanjali", 14500, QT_TRANSLATE_NOOP("Kivi", "Gitanjalis"), true},
    {"birmingham-letter", 6900, QT_TRANSLATE_NOOP("Kivi", "Letters from Birmingham Jail"), false},
    {"jobs-stanford", 2270, QT_TRANSLATE_NOOP("Kivi", "Steve Jobs Stanford speeches"), false},
    {"mlk-dream", 1666, QT_TRANSLATE_NOOP("Kivi", "I Have a Dream speeches"), true},
    {"nehru-tryst", 1100, QT_TRANSLATE_NOOP("Kivi", "Tryst with Destiny speeches"), true},
    {"vivekananda-1893", 472, QT_TRANSLATE_NOOP("Kivi", "Vivekananda Chicago speeches"), false},
    {"gettysburg", 272, QT_TRANSLATE_NOOP("Kivi", "Gettysburg Addresses"), true},
    {"preamble-india", 85, QT_TRANSLATE_NOOP("Kivi", "Preambles of India's Constitution"), false},
};

const Rung *within(qint64 words, double lowest, double highest, bool famousOnly) {
    for (const Rung &rung : kRungs) {
        const double multiple = double(words) / rung.words;
        if ((!famousOnly || rung.famous) && multiple >= lowest && multiple <= highest)
            return &rung;
    }
    return nullptr;
}

// The first Harry Potter wherever it gives a small multiple, then a famous work, then any.
const Rung *rungFor(qint64 words) {
    for (const Rung &rung : kRungs) {
        const double multiple = double(words) / rung.words;
        if (QLatin1StringView(rung.id) == "hp1"_L1 && multiple >= 2.0 && multiple < kTenth)
            return &rung;
    }
    for (const auto &[lowest, highest] : {std::pair(2.0, kTenth), std::pair(1.0, 20.0)}) {
        for (const bool famousOnly : {true, false}) {
            if (const Rung *rung = within(words, lowest, highest, famousOnly))
                return rung;
        }
    }
    return nullptr;
}

} // namespace

QString WordLadder::multiple(double n) {
    if (n >= kTenth)
        return grouped(qint64(std::round(n)));
    QString text = QString::number(n, 'f', 1);
    if (text.endsWith(u".0"_s))
        text.chop(2);
    return text;
}

std::optional<LadderPick> WordLadder::pick(qint64 words) {
    const Rung *rung = words < kFewestWords ? nullptr : rungFor(words);
    if (!rung)
        return std::nullopt;
    const double times = double(words) / rung->words;
    const double rounded = times < kTenth ? std::round(times * 10.0) / 10.0 : std::round(times);
    return LadderPick{QString::fromLatin1(rung->id), times,
                      multiple(rounded) + u' ' + shown(Message{rung->many, {}, {}})};
}

} // namespace kivi::ui
