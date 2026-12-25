#include "core/record_stats.h"

#include <QHash>
#include <QLocale>

#include <algorithm>
#include <cmath>

namespace Kivi {

namespace {

bool isFinished(const RecordHistoryTake &take) {
    if (RecordRecent::isUnfinishedStatus(take.status))
        return false;
    return !take.displayText().trimmed().isEmpty();
}

bool isEdit(const RecordHistoryTake &take) {
    return take.captureMode == QLatin1String("edit");
}

QDateTime localDateOfUtc(const QDateTime &utc) {
    return utc.isValid() ? utc.toUTC().toLocalTime() : utc;
}

QString sentenceCase(QString text) {
    if (!text.isEmpty())
        text[0] = text[0].toUpper();
    return text;
}

} // namespace

QString RecordStatSlide::label() const {
    switch (kind) {
    case Kind::Today:
        return QStringLiteral("Words today");
    case Kind::Saved:
        return QStringLiteral("Saved today");
    case Kind::TopApp:
        return QStringLiteral("Where you talk most");
    case Kind::AllTime:
        break;
    }
    return QStringLiteral("Words, all time");
}

bool RecordStatSlide::shareable() const {
    if (kind == Kind::Today && figure == QLatin1String("No words yet"))
        return false;
    if (kind == Kind::AllTime)
        return figure != QStringLiteral("Counting…");
    return true;
}

QString RecordStatSlide::rawName() const {
    switch (kind) {
    case Kind::Today:
        return QStringLiteral("today");
    case Kind::Saved:
        return QStringLiteral("saved");
    case Kind::TopApp:
        return QStringLiteral("topApp");
    case Kind::AllTime:
        break;
    }
    return QStringLiteral("allTime");
}

QString RecordStatSlide::art(bool night) const {
    QString artKind;
    switch (kind) {
    case Kind::Today:
        artKind = QStringLiteral("words-today");
        break;
    case Kind::Saved:
        artKind = QStringLiteral("time-saved");
        break;
    case Kind::TopApp:
        artKind = QStringLiteral("top-app");
        break;
    case Kind::AllTime:
        artKind = QStringLiteral("all-time");
        break;
    }
    return QStringLiteral("StatsArt-") + (night ? QStringLiteral("night") : QStringLiteral("paper"))
           + QLatin1Char('-') + artKind + QStringLiteral(".jpg");
}

QVariantMap RecordStatSlide::toVariantMap() const {
    QString kindName;
    int kindIndex = 0;
    switch (kind) {
    case Kind::Today:
        kindName = QStringLiteral("today");
        kindIndex = 0;
        break;
    case Kind::Saved:
        kindName = QStringLiteral("saved");
        kindIndex = 1;
        break;
    case Kind::TopApp:
        kindName = QStringLiteral("topApp");
        kindIndex = 2;
        break;
    case Kind::AllTime:
        kindName = QStringLiteral("allTime");
        kindIndex = 3;
        break;
    }
    return QVariantMap{
        {QStringLiteral("kind"), kindName},
        {QStringLiteral("kindIndex"), kindIndex},
        {QStringLiteral("figure"), figure},
        {QStringLiteral("unit"), unit.value_or(QString())},
        {QStringLiteral("hasUnit"), unit.has_value()},
        {QStringLiteral("line"), line.value_or(QString())},
        {QStringLiteral("hasLine"), line.has_value()},
        {QStringLiteral("comparison"), comparison.value_or(QString())},
        {QStringLiteral("onThisPc"), onThisPc},
        {QStringLiteral("label"), label()},
        {QStringLiteral("shareable"), shareable()},
        {QStringLiteral("rawName"), rawName()},
        {QStringLiteral("artPaper"), art(false)},
        {QStringLiteral("artNight"), art(true)},
    };
}

const QVector<RecordLadder::Rung> &RecordLadder::ladder() {
    static const QVector<Rung> rungs{
        {QStringLiteral("preamble-india"), QStringLiteral("Preamble to the Constitution of India"), 85, 0,
         QStringLiteral("Preamble of India's Constitution"), QStringLiteral("Preambles of India's Constitution"), false},
        {QStringLiteral("gettysburg"), QStringLiteral("The Gettysburg Address"), 272, 0,
         QStringLiteral("Gettysburg Address"), QStringLiteral("Gettysburg Addresses"), true},
        {QStringLiteral("vivekananda-1893"), QStringLiteral("Swami Vivekananda's 1893 Chicago opening address"), 472, 0,
         QStringLiteral("Vivekananda Chicago speech"), QStringLiteral("Vivekananda Chicago speeches"), false},
        {QStringLiteral("nehru-tryst"), QStringLiteral("Nehru's Tryst with Destiny speech"), 1100, 0,
         QStringLiteral("Tryst with Destiny"), QStringLiteral("Tryst with Destiny speeches"), true},
        {QStringLiteral("mlk-dream"), QStringLiteral("I Have a Dream"), 1666, 0,
         QStringLiteral("I Have a Dream speech"), QStringLiteral("I Have a Dream speeches"), true},
        {QStringLiteral("jobs-stanford"), QStringLiteral("Steve Jobs's 2005 Stanford commencement speech"), 2270, 0,
         QStringLiteral("Steve Jobs Stanford speech"), QStringLiteral("Steve Jobs Stanford speeches"), false},
        {QStringLiteral("birmingham-letter"), QStringLiteral("Letter from Birmingham Jail"), 6900, 0,
         QStringLiteral("Letter from Birmingham Jail"), QStringLiteral("Letters from Birmingham Jail"), false},
        {QStringLiteral("gitanjali"), QStringLiteral("Gitanjali (Song Offerings) by Rabindranath Tagore"), 14500, 123,
         QStringLiteral("Gitanjali"), QStringLiteral("Gitanjalis"), true},
        {QStringLiteral("christmas-carol"), QStringLiteral("A Christmas Carol"), 28500, 211,
         QStringLiteral("Christmas Carol"), QStringLiteral("Christmas Carols"), false},
        {QStringLiteral("gatsby"), QStringLiteral("The Great Gatsby"), 48000, 289,
         QStringLiteral("Great Gatsby"), QStringLiteral("Great Gatsbys"), true},
        {QStringLiteral("hp1"), QStringLiteral("Harry Potter and the Philosopher's Stone"), 77000, 505,
         QStringLiteral("Harry Potter"), QStringLiteral("Harry Potters"), true},
        {QStringLiteral("hobbit"), QStringLiteral("The Hobbit"), 95000, 662,
         QStringLiteral("Hobbit"), QStringLiteral("Hobbits"), true},
        {QStringLiteral("pride-prejudice"), QStringLiteral("Pride and Prejudice"), 122000, 695,
         QStringLiteral("Pride and Prejudice"), QStringLiteral("Pride and Prejudices"), false},
        {QStringLiteral("hp4"), QStringLiteral("Harry Potter and the Goblet of Fire"), 191000, 1254,
         QStringLiteral("Goblet of Fire"), QStringLiteral("Goblets of Fire"), false},
        {QStringLiteral("hp5"), QStringLiteral("Harry Potter and the Order of the Phoenix"), 257000, 1741,
         QStringLiteral("Order of the Phoenix"), QStringLiteral("Orders of the Phoenix"), false},
        {QStringLiteral("lotr"), QStringLiteral("The Lord of the Rings (all three volumes)"), 470000, 3221,
         QStringLiteral("Lord of the Rings"), QStringLiteral("Lord of the Rings trilogies"), true},
        {QStringLiteral("war-and-peace"), QStringLiteral("War and Peace (Maude translation)"), 563000, 3614,
         QStringLiteral("War and Peace"), QStringLiteral("War and Peaces"), true},
        {QStringLiteral("hp-series"), QStringLiteral("The complete Harry Potter series (7 books)"), 1084000, 7476,
         QStringLiteral("whole Harry Potter series"), QStringLiteral("whole Harry Potter series"), true},
    };
    return rungs;
}

QString RecordLadder::multiple(double n) {
    if (n < 9.95) {
        QString text = QString::number(n, 'f', 1);
        if (text.endsWith(QStringLiteral(".0")))
            text.chop(2);
        return text;
    }
    return RecordCopy::number(static_cast<qint64>(std::round(n)));
}

std::optional<RecordLadder::Pick> RecordLadder::pickFor(qint64 words) {
    return pickFor(words, ladder());
}

std::optional<RecordLadder::Pick> RecordLadder::pickFor(qint64 words, const QVector<Rung> &custom) {
    if (words < 100)
        return std::nullopt;
    QVector<Rung> rows;
    for (const Rung &rung : custom) {
        if (rung.words > 0 && !rung.plural.isEmpty())
            rows.append(rung);
    }
    std::stable_sort(rows.begin(), rows.end(),
                     [](const Rung &a, const Rung &b) { return a.words > b.words; });

    auto inRange = [&](double lo, double hi, bool famous) -> std::optional<QPair<Rung, double>> {
        for (const Rung &rung : rows) {
            if (famous && !rung.famous)
                continue;
            const double value = static_cast<double>(words) / static_cast<double>(rung.words);
            if (value >= lo && value <= hi)
                return QPair<Rung, double>{rung, value};
        }
        return std::nullopt;
    };

    std::optional<QPair<Rung, double>> picked;
    for (const Rung &rung : rows) {
        if (rung.id != QLatin1String("hp1"))
            continue;
        const double value = static_cast<double>(words) / static_cast<double>(rung.words);
        if (value >= 2.0 && value < 9.95)
            picked = QPair<Rung, double>{rung, value};
        break;
    }
    if (!picked.has_value()) {
        picked = inRange(2.0, 9.95, true);
        if (!picked.has_value())
            picked = inRange(2.0, 9.95, false);
        if (!picked.has_value())
            picked = inRange(1.0, 20.0, true);
        if (!picked.has_value())
            picked = inRange(1.0, 20.0, false);
    }
    if (!picked.has_value())
        return std::nullopt;
    const Rung rung = picked->first;
    const double value = picked->second;
    const double rounded = value < 9.95 ? std::round(value * 10.0) / 10.0 : std::round(value);
    Pick pick;
    pick.rung = rung;
    pick.multiple = value;
    pick.big = multiple(rounded) + QLatin1Char(' ') + (rounded == 1.0 ? rung.one : rung.plural);
    return pick;
}

QString RecordStats::counting() {
    return QStringLiteral("Counting…");
}

int RecordStats::words(const QString &text) {
    int count = 0;
    bool inWord = false;
    for (const QChar ch : text) {
        const bool separator = ch == QLatin1Char('\t') || ch == QLatin1Char('\n') || ch == QLatin1Char('\r')
                               || ch == QLatin1Char(' ');
        if (separator) {
            inWord = false;
        } else if (!inWord) {
            inWord = true;
            ++count;
        }
    }
    return count;
}

RecordStats::Day RecordStats::compute(const QVector<RecordHistoryTake> &all,
                                      const QDateTime &nowLocal,
                                      const RecordHomeConversations &conversations,
                                      const std::optional<Stored> &lifetime) {
    const QDate today = nowLocal.toLocalTime().date();
    int conversationTurnsToday = 0;
    for (const QDateTime &turn : conversations.turns) {
        if (localDateOfUtc(turn).date() == today)
            ++conversationTurnsToday;
    }

    QVector<RecordHistoryTake> finishedToday;
    for (const RecordHistoryTake &take : all) {
        if (localDateOfUtc(take.timestampUtc).date() == today && isFinished(take))
            finishedToday.append(take);
    }

    int wordCount = 0;
    for (const RecordHistoryTake &take : finishedToday) {
        if (!isEdit(take))
            wordCount += words(take.displayText());
    }

    struct AppGroup {
        QString label;
        int words = 0;
        int takes = 0;
    };
    QVector<AppGroup> groups;
    auto findGroup = [&](const QString &label) -> int {
        for (int i = 0; i < groups.size(); ++i) {
            if (groups.at(i).label.compare(label, Qt::CaseInsensitive) == 0)
                return i;
        }
        return -1;
    };
    for (const RecordHistoryTake &take : finishedToday) {
        const QString label = RecordCopy::appLabel(take.exePath, take.appName);
        int index = findGroup(label);
        if (index < 0) {
            groups.append(AppGroup{label, 0, 0});
            index = groups.size() - 1;
        }
        groups[index].takes += 1;
        if (!isEdit(take))
            groups[index].words += words(take.displayText());
    }
    QVector<AppWords> apps;
    for (const AppGroup &group : groups) {
        if (group.words > 0)
            apps.append(AppWords{group.label, group.words, group.takes});
    }
    std::stable_sort(apps.begin(), apps.end(), [](const AppWords &a, const AppWords &b) {
        if (a.words != b.words)
            return a.words > b.words;
        if (a.takes != b.takes)
            return a.takes > b.takes;
        return a.app.compare(b.app, Qt::CaseInsensitive) < 0;
    });

    std::optional<qint64> lifetimeValue;
    if (!lifetime.has_value()) {
        qint64 sum = 0;
        for (const RecordHistoryTake &take : all) {
            if (isFinished(take) && !isEdit(take))
                sum += words(take.displayText());
        }
        lifetimeValue = sum;
    } else if (lifetime->hasWords) {
        lifetimeValue = lifetime->words;
    }

    QVector<RecordHistoryTake> nonEditToday;
    for (const RecordHistoryTake &take : finishedToday) {
        if (!isEdit(take))
            nonEditToday.append(take);
    }
    double seconds = 0.0;
    bool durationsKnown = !nonEditToday.isEmpty();
    for (const RecordHistoryTake &take : nonEditToday) {
        if (!(take.durationSeconds > 0.0))
            durationsKnown = false;
        seconds += std::max(0.0, take.durationSeconds);
    }
    // Windows checks every non-edit take's duration > 0 separately from the
    // clamped sum; a zero or missing duration makes DurationsKnown false.
    if (durationsKnown) {
        for (const RecordHistoryTake &take : nonEditToday) {
            if (!(take.durationSeconds > 0.0)) {
                durationsKnown = false;
                break;
            }
        }
    }

    Day day;
    day.takes = finishedToday.size() + conversationTurnsToday;
    day.words = wordCount;
    day.apps = apps;
    day.lifetime = lifetimeValue;
    day.hasEverTaken = !all.isEmpty() || !conversations.recent.isEmpty();
    day.seconds = seconds;
    day.durationsKnown = durationsKnown;
    return day;
}

RecordStats::Minutes RecordStats::minutes(int minutesValue) {
    if (minutesValue < 60)
        return {QString::number(minutesValue), QStringLiteral("min")};
    const int hours = minutesValue / 60;
    const int rest = minutesValue % 60;
    if (rest != 0)
        return {QStringLiteral("%1 h %2").arg(hours).arg(rest), QStringLiteral("min")};
    return {QString::number(hours), QStringLiteral("h")};
}

QVector<RecordStatSlide> RecordStats::slides(const Day &day, bool historyWhole) {
    const QString wordWord = day.words == 1 ? QStringLiteral("word") : QStringLiteral("words");
    QVector<RecordStatSlide> result;
    RecordStatSlide today;
    today.kind = RecordStatSlide::Kind::Today;
    if (day.words == 0) {
        today.figure = QStringLiteral("No words yet");
        today.line = QStringLiteral("today");
    } else {
        today.figure = RecordCopy::number(day.words);
        today.line = day.takes == 1
                         ? wordWord + QStringLiteral(" today, in 1 take")
                         : wordWord + QStringLiteral(" today, in ") + RecordCopy::number(day.takes) + QStringLiteral(" takes");
    }
    result.append(today);
    if (!day.hasEverTaken)
        return result;

    if (day.durationsKnown && day.words > 0) {
        const int saved = std::max(0, static_cast<int>(std::floor(static_cast<double>(day.words) / TypingWpm
                                                                      - day.seconds / 60.0)));
        if (saved > 0) {
            const Minutes m = minutes(saved);
            RecordStatSlide slide;
            slide.kind = RecordStatSlide::Kind::Saved;
            slide.figure = m.figure;
            slide.unit = m.unit;
            slide.line = QStringLiteral("of typing saved today");
            result.append(slide);
        }
    }
    if (!day.apps.isEmpty() && !day.apps.first().app.isEmpty()) {
        const AppWords &top = day.apps.first();
        RecordStatSlide slide;
        slide.kind = RecordStatSlide::Kind::TopApp;
        slide.figure = top.app;
        slide.line = QStringLiteral("is where you talk most: ") + RecordCopy::plural(top.words, QStringLiteral("word"),
                                                                                     QStringLiteral("words"))
                      + QStringLiteral(" today");
        result.append(slide);
    }
    if (!day.lifetime.has_value()) {
        RecordStatSlide slide;
        slide.kind = RecordStatSlide::Kind::AllTime;
        slide.figure = counting();
        slide.line = QStringLiteral("your words since you started");
        result.append(slide);
    } else if (*day.lifetime > 0) {
        const qint64 lifetime = *day.lifetime;
        const QString word = lifetime == 1 ? QStringLiteral("word") : QStringLiteral("words");
        const QString figure = RecordCopy::number(lifetime);
        RecordStatSlide slide;
        slide.kind = RecordStatSlide::Kind::AllTime;
        slide.figure = figure;
        if (!historyWhole) {
            slide.line = word + QStringLiteral(" on this PC so far");
            slide.onThisPc = true;
        } else {
            const std::optional<RecordLadder::Pick> pick = RecordLadder::pickFor(lifetime);
            if (pick.has_value()) {
                slide.line = word + QStringLiteral(" since you started.\nAbout ") + pick->big + QStringLiteral(".");
                slide.comparison = pick->big;
            } else {
                slide.line = word + QStringLiteral(" since you started");
            }
        }
        result.append(slide);
    }
    return result;
}

QVariantList RecordStats::slidesVariant(const QVector<RecordStatSlide> &slidesValue) {
    QVariantList list;
    list.reserve(slidesValue.size());
    for (const RecordStatSlide &slide : slidesValue)
        list.append(slide.toVariantMap());
    return list;
}

QVariantMap RecordStats::dayVariant(const Day &day) {
    QVariantList apps;
    for (const AppWords &app : day.apps)
        apps.append(QVariantMap{{QStringLiteral("app"), app.app}, {QStringLiteral("words"), app.words},
                                {QStringLiteral("takes"), app.takes}});
    return QVariantMap{
        {QStringLiteral("takes"), day.takes},
        {QStringLiteral("words"), day.words},
        {QStringLiteral("apps"), apps},
        {QStringLiteral("hasLifetime"), day.lifetime.has_value()},
        {QStringLiteral("lifetime"), day.lifetime.value_or(0)},
        {QStringLiteral("hasEverTaken"), day.hasEverTaken},
        {QStringLiteral("seconds"), day.seconds},
        {QStringLiteral("durationsKnown"), day.durationsKnown},
    };
}

} // namespace Kivi
