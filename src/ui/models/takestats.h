#pragma once

#include "core/types.h"
#include "ui/models/recentlayout.h"

#include <QDateTime>
#include <QString>
#include <QVector>

#include <optional>
#include <utility>

namespace kivi::ui {

// The all-time count taken from the whole store. No value yet means it is still being counted.
struct StoredWords {
    std::optional<qint64> words;
};

struct DayStats {
    int takes = 0;
    int words = 0;
    struct App {
        QString name;
        int words = 0;
        int takes = 0;
    };
    QVector<App> apps;
    std::optional<qint64> lifetimeWords;
    bool hasEverTaken = false;
    double seconds = 0;
    bool durationsKnown = false;
};

// Words, minutes and the top app of a day.
class TakeStats {
public:
    static constexpr double typingWpm = 51.56;

    static int words(const QString &text);
    // Without stored, the all-time count is that of the takes given.
    static DayStats day(const QVector<RecentFinished> &takes, const Conversations &conversations,
                        const QDateTime &nowLocal, std::optional<StoredWords> stored = std::nullopt);
    // The figure, and its unit ("min" or "h").
    static std::pair<QString, Message> minutes(int minutes);

private:
    TakeStats() = delete;
};

} // namespace kivi::ui
