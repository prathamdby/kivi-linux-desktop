#pragma once

#include <QString>

#include <optional>

namespace kivi::ui {

struct LadderPick {
    QString id;
    double multiple = 0;
    QString big; // "2 Gettysburg Addresses", translated
};

// The comparison a word count picks.
class WordLadder {
public:
    static std::optional<LadderPick> pick(qint64 words);
    static QString multiple(double n);

private:
    WordLadder() = delete;
};

} // namespace kivi::ui
