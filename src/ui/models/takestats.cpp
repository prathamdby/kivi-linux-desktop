#include "ui/models/takestats.h"

#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

// A voice edit changes words already there, so what was said to make it is not counted.
int dictated(const RecentFinished &take) {
    return take.mode == RecentMode::Edit ? 0 : TakeStats::words(take.words());
}

// Apps with words today: most words, then most takes, then by name.
QVector<DayStats::App> appsOf(const QVector<RecentFinished> &takes) {
    QVector<DayStats::App> apps;
    for (const RecentFinished &take : takes) {
        const QString name = takeApp(take.appName, take.appId);
        auto app = std::find_if(apps.begin(), apps.end(), [&name](const DayStats::App &item) {
            return item.name.compare(name, Qt::CaseInsensitive) == 0;
        });
        if (app == apps.end())
            app = apps.insert(apps.end(), {name, 0, 0});
        app->words += dictated(take);
        ++app->takes;
    }
    apps.removeIf([](const DayStats::App &app) { return app.words == 0; });
    std::sort(apps.begin(), apps.end(), [](const DayStats::App &a, const DayStats::App &b) {
        if (a.words != b.words)
            return a.words > b.words;
        if (a.takes != b.takes)
            return a.takes > b.takes;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return apps;
}

// How long today's dictation took; known only when every take says.
void measure(const QVector<RecentFinished> &takes, DayStats &day) {
    int dictations = 0;
    int timed = 0;
    for (const RecentFinished &take : takes) {
        if (take.mode == RecentMode::Edit)
            continue;
        ++dictations;
        if (take.durationSeconds > 0) {
            ++timed;
            day.seconds += take.durationSeconds;
        }
    }
    day.durationsKnown = dictations > 0 && timed == dictations;
}

} // namespace

int TakeStats::words(const QString &text) {
    static const QRegularExpression gap(u"[ \t\r\n]+"_s);
    return int(text.split(gap, Qt::SkipEmptyParts).size());
}

DayStats TakeStats::day(const QVector<RecentFinished> &takes, const Conversations &conversations,
                        const QDateTime &nowLocal, std::optional<StoredWords> stored) {
    QVector<RecentFinished> today;
    qint64 allWords = 0;
    for (const RecentFinished &take : takes) {
        if (!hasResult(take))
            continue;
        allWords += dictated(take);
        if (sameDay(take.atUtc, nowLocal))
            today.append(take);
    }
    DayStats day;
    for (const RecentFinished &take : today)
        day.words += dictated(take);
    const auto turns = std::count_if(conversations.turnsUtc.cbegin(), conversations.turnsUtc.cend(),
                                     [&nowLocal](const QDateTime &at) { return sameDay(at, nowLocal); });
    day.takes = int(today.size() + turns);
    day.apps = appsOf(today);
    day.lifetimeWords = stored ? stored->words : std::optional<qint64>(allWords);
    day.hasEverTaken = !takes.isEmpty() || !conversations.recent.isEmpty();
    measure(today, day);
    return day;
}

std::pair<QString, Message> TakeStats::minutes(int minutes) {
    const Message unit{QT_TRANSLATE_NOOP("Kivi", "min"), {}, {}};
    if (minutes < 60)
        return {QString::number(minutes), unit};
    if (minutes % 60 != 0)
        return {u"%1 h %2"_s.arg(minutes / 60).arg(minutes % 60), unit};
    return {QString::number(minutes / 60), {QT_TRANSLATE_NOOP("Kivi", "h"), {}, {}}};
}

} // namespace kivi::ui
