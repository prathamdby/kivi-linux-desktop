#pragma once

#include "core/types.h"

#include <QString>

namespace kivi::ui {

struct UsageLeft {
    bool loaded = false;
    bool allowed = true;
    QString reason;
    bool hasWeeklyRemaining = false;
    qint64 weeklyRemaining = 0;
    bool hasWordsRemaining = false;
    qint64 wordsRemaining = 0;
};

// The word-limit callout. Empty means it stays hidden.
class LimitNotice {
public:
    static Message limit(const UsageLeft &usage);

private:
    LimitNotice() = delete;
};

} // namespace kivi::ui
