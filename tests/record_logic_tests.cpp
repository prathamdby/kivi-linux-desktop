#include <QDateTime>
#include <QJsonDocument>
#include <QLocale>
#include <QTimeZone>
#include <QtTest>

#include "core/record_recent.h"
#include "core/record_space.h"
#include "core/record_stats.h"

using namespace Kivi;

namespace {

QDateTime utcAt(const QDate &date, const QTime &time) {
    return QDateTime(date, time, QTimeZone::UTC);
}

QDateTime localAt(const QDate &date, const QTime &time) {
    return QDateTime(date, time, QTimeZone::systemTimeZone());
}

RecordHistoryTake finishedTake(const QString &id, const QDateTime &when, const QString &text) {
    RecordHistoryTake take;
    take.clientTakeId = id;
    take.timestampUtc = when;
    take.text = text;
    take.status = QStringLiteral("done");
    take.exePath = QStringLiteral("slack.exe");
    take.captureMode = QStringLiteral("dictate");
    return take;
}

RecordFailedTake failedTake(const QString &key, const QDateTime &when, bool canRetry) {
    RecordFailedTake take;
    take.key = key;
    take.takeId = key;
    take.createdAt = when;
    take.canRetry = canRetry;
    take.formattedText = QStringLiteral("saved ") + key;
    take.exePath = QStringLiteral("slack.exe");
    return take;
}

QVariantMap rowById(const QVariantList &rows, const QString &id) {
    for (const QVariant &item : rows) {
        const QVariantMap row = item.toMap();
        if (row.value(QStringLiteral("id")).toString() == id)
            return row;
    }
    return {};
}

} // namespace

class RecordLogicTests : public QObject {
    Q_OBJECT

private slots:
    void copyStrings() {
        QCOMPARE(RecordCopy::offlineHint(),
                 QStringLiteral("Takes stay on this PC. Retry them when you\u2019re back online."));
        QCOMPARE(RecordCopy::number(1234), QStringLiteral("1,234"));
        QCOMPARE(RecordCopy::number(1234567), QStringLiteral("12,34,567"));
        QCOMPARE(RecordCopy::plural(1, QStringLiteral("take"), QStringLiteral("takes")), QStringLiteral("1 take"));
        QCOMPARE(RecordCopy::plural(1200, QStringLiteral("word"), QStringLiteral("words")),
                 QStringLiteral("1,200 words"));
        QCOMPARE(RecordCopy::preview(QStringLiteral("  hello\nworld\tthere  ")), QStringLiteral("hello world there"));
        QCOMPARE(RecordCopy::appLabel(QStringLiteral("C:/Apps/slack.exe"), QString()), QStringLiteral("Slack"));
        QCOMPARE(RecordCopy::appLabel(QString(), QString()), QString());

        const QDateTime morning = localAt(QDate(2026, 3, 20), QTime(9, 5));
        const QDateTime afternoon = localAt(QDate(2026, 3, 20), QTime(13, 5));
        const QDateTime now = localAt(QDate(2026, 3, 20), QTime(15, 0));
        QCOMPARE(RecordCopy::time(morning), QStringLiteral("9:05\u202FAM"));
        QCOMPARE(RecordCopy::time(afternoon), QStringLiteral("1:05\u202FPM"));
        QCOMPARE(RecordCopy::dayTitle(now, now), QStringLiteral("Today"));
        QCOMPARE(RecordCopy::dayTitle(now.addDays(-1), now), QStringLiteral("Yesterday"));
        const QLocale india(QLocale::English, QLocale::India);
        QCOMPARE(RecordCopy::dayTitle(now.addDays(-6), now), india.toString(now.addDays(-6).date(), QStringLiteral("dddd")));
        QCOMPARE(RecordCopy::dayTitle(now.addDays(-8), now), india.toString(now.addDays(-8).date(), QStringLiteral("d MMMM")));
        QCOMPARE(RecordCopy::rowTime(morning, now), QStringLiteral("9:05\u202FAM"));
        QCOMPARE(RecordCopy::rowTime(now.addDays(-1), now), QStringLiteral("Yesterday"));
        QVERIFY(RecordCopy::rowTimeTip(morning, now).isEmpty());
        QCOMPARE(RecordCopy::rowTimeTip(now.addDays(-1), now),
                 QStringLiteral("Yesterday, ") + RecordCopy::time(now.addDays(-1)));
    }

    void limitCallout() {
        RecordShellUsage usage;
        QVERIFY(RecordCopy::limitText(usage).isEmpty());
        usage.loaded = true;
        usage.allowed = true;
        QVERIFY(RecordCopy::limitText(usage).isEmpty());

        usage.allowed = false;
        usage.reason = QStringLiteral("weekly_word_limit_exceeded");
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("You\u2019ve used this week\u2019s words. They reset on Monday."));
        usage.reason = QStringLiteral("monthly_word_limit_exceeded");
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("You\u2019ve used this month\u2019s words. They renew next month."));
        usage.reason = QStringLiteral("monthly_audio_limit_exceeded");
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("You\u2019ve used this month\u2019s talking time. It renews next month."));
        usage.reason = QStringLiteral("org_disabled");
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("Your workspace is turned off. Ask its admin to turn it back on."));

        usage.reason = QStringLiteral("other");
        usage.hasWeeklyRemaining = true;
        usage.weeklyRemaining = 0;
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("You\u2019ve used this week\u2019s words. They reset on Monday."));
        usage.hasWeeklyRemaining = false;
        usage.hasWordsRemaining = true;
        usage.wordsRemaining = 0;
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("You\u2019ve used this month\u2019s words. They renew next month."));
        usage.hasWordsRemaining = false;
        QCOMPARE(RecordCopy::limitText(usage),
                 QStringLiteral("Kivi can\u2019t take new words right now. Settings \u25B8 Plan says why."));
    }

    void retryCopy() {
        RecordFailedTake take = failedTake(QStringLiteral("k"), utcAt(QDate(2026, 3, 20), QTime(12, 0)), true);
        const TakeRetryCopy::RowText saved = TakeRetryCopy::recordRow(take, TakeRetryStage::None, false, false);
        QCOMPARE(saved.title, QStringLiteral("We couldn\u2019t finish this take."));
        QCOMPARE(saved.line, QStringLiteral("saved k"));

        const TakeRetryCopy::RowText automatic =
            TakeRetryCopy::recordRow(take, TakeRetryStage::RetryingAutomatically, false, false);
        QCOMPARE(automatic.title, QStringLiteral("Kivi is trying this take again"));
        QCOMPARE(automatic.line, QStringLiteral("Retrying once on its own. Sending your recording\u2026"));

        const TakeRetryCopy::RowText waiting = TakeRetryCopy::recordRow(take, TakeRetryStage::Waiting, false, false);
        QCOMPARE(waiting.title, QStringLiteral("Waiting to retry this take"));

        const TakeRetryCopy::RowText offline =
            TakeRetryCopy::recordRow(take, TakeRetryStage::None, true, true);
        QCOMPARE(offline.title, QStringLiteral("Still couldn\u2019t finish. You\u2019re offline."));
        QCOMPARE(offline.line, QStringLiteral("Retry when you\u2019re back online."));

        take.formattedText.clear();
        take.rawText.clear();
        take.canRetry = false;
        const TakeRetryCopy::RowText empty = TakeRetryCopy::recordRow(take, TakeRetryStage::None, false, false);
        QCOMPARE(empty.title, QStringLiteral("Nothing was recorded in this take."));
        QCOMPARE(empty.line, QStringLiteral("There\u2019s nothing to try again with."));

        QCOMPARE(TakeRetryCopy::chip(TakeRetryStage::None), QString());
        QCOMPARE(TakeRetryCopy::chip(TakeRetryStage::Waiting), QStringLiteral("Waiting"));
        QCOMPARE(TakeRetryCopy::chip(TakeRetryStage::Retrying), QStringLiteral("Retrying"));
        QCOMPARE(TakeRetryCopy::retryAllProgress(0, 3), QStringLiteral("Retrying 1 of 3"));
        QCOMPARE(TakeRetryCopy::retryAllTooltip(1), QStringLiteral("1 take to retry"));
        QCOMPARE(TakeRetryCopy::retryAllTooltip(2), QStringLiteral("2 takes to retry"));
        QCOMPARE(TakeRetryCopy::retryAllSummary(1, 0), QStringLiteral("It\u2019s back in Recent."));
        QCOMPARE(TakeRetryCopy::retryAllSummary(2, 1),
                 QStringLiteral("2 takes are back in Recent. 1 still couldn\u2019t finish."));
        QCOMPARE(TakeRetryCopy::offlineBadge(), QStringLiteral("Offline"));
        QCOMPARE(TakeRetryCopy::offlineBadgeTooltip(), RecordCopy::offlineHint());

        QCOMPARE(RecordRetrySummary::title(1), QStringLiteral("1 take to retry"));
        QCOMPARE(RecordRetrySummary::title(1200), QStringLiteral("1,200 takes to retry"));
        QCOMPARE(RecordRetrySummary::line(false), QStringLiteral("Kivi kept what you said."));
        QCOMPARE(RecordRetrySummary::line(true), QStringLiteral("Retry when you\u2019re back online."));
        QCOMPARE(RecordRetrySummary::moreTitle(5), QStringLiteral("5 more in History"));
        QCOMPARE(RecordRetrySummary::toggleTitle(false, 1), QStringLiteral("View"));
        QCOMPARE(RecordRetrySummary::toggleTitle(false, 2), QStringLiteral("View all"));
        QCOMPARE(RecordRetrySummary::toggleTitle(true, 2), QStringLiteral("Hide"));
    }

    void recentLayout() {
        QCOMPARE(RecordRecent::RecentRows, 4);
        QCOMPARE(RecordRecent::RetryWindowDays, 2);
        QCOMPARE(RecordRecent::ClockSlackMinutes, 5);

        const QDateTime now = utcAt(QDate(2026, 3, 20), QTime(12, 0));
        QVector<RecordHistoryTake> takes;
        for (int i = 0; i < 6; ++i)
            takes.append(finishedTake(QString::number(i), now.addSecs(-i * 60), QStringLiteral("word %1").arg(i)));
        takes[1].status = QStringLiteral("rawOnly");
        takes[2].localCaptureId = QStringLiteral("22222222-2222-2222-2222-222222222222");

        RecordFailedTake retryable = failedTake(QStringLiteral("0"), now.addSecs(-30), true);
        RecordFailedTake stale = failedTake(QStringLiteral("stale"), now.addDays(-3), true);
        RecordFailedTake kept = failedTake(QStringLiteral("kept"), now.addDays(-1), true);
        RecordFailedTake dropped = failedTake(QStringLiteral("dropped"), now, false);
        dropped.captureId = takes[2].localCaptureId;

        const QDateTime since = now.addDays(-RecordRecent::RetryWindowDays);
        const RecordRecentLayout layout =
            RecordRecent::layout(takes, {retryable, stale, kept, dropped}, {}, RecordRecent::RecentRows, now, since);

        QCOMPARE(layout.toRetry.size(), 2);
        QCOMPARE(layout.toRetry.at(0).failed.key, QStringLiteral("0"));
        QCOMPARE(layout.toRetry.at(1).failed.key, QStringLiteral("kept"));
        QCOMPARE(layout.rows.size(), 4);
        QStringList rowIds;
        for (const RecordRecentRow &row : layout.rows)
            rowIds.append(row.id);
        QVERIFY(!rowIds.contains(QStringLiteral("take:0")));
        QVERIFY(!rowIds.contains(QStringLiteral("take:1")));
        QVERIFY(!rowIds.contains(QStringLiteral("take:2")));
        QCOMPARE(layout.rows.at(0).id, QStringLiteral("failed:dropped"));
        QCOMPARE(layout.rows.at(1).id, QStringLiteral("take:3"));

        const QVariantMap view = RecordRecent::view(layout, now.toLocalTime(), false);
        QCOMPARE(view.value(QStringLiteral("summaryCount")).toInt(), 2);
        QCOMPARE(view.value(QStringLiteral("retryAllCount")).toInt(), 3);
        const QVariantList finished = view.value(QStringLiteral("rows")).toList();
        QCOMPARE(finished.at(1).toMap().value(QStringLiteral("appLabel")).toString(), QStringLiteral("Slack"));
        QCOMPARE(finished.at(1).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("finished"));

        QHash<QString, TakeRetryStage> stages;
        stages.insert(retryable.effectiveKey(), TakeRetryStage::Retrying);
        QCOMPARE(RecordRecent::retryAllCount({retryable, kept}, stages), 1);

        QSet<QString> openings;
        openings.insert(takes[2].localCaptureId);
        const QVector<RecordHistoryTake> hidden = RecordRecent::withoutOpenings(takes, openings);
        QCOMPARE(hidden.size(), 5);
        for (const RecordHistoryTake &take : hidden)
            QVERIFY(take.clientTakeId != QStringLiteral("2"));
    }

    void clockSlackAndPins() {
        const QDateTime now = utcAt(QDate(2026, 3, 20), QTime(12, 0));
        const QDateTime within = now.addSecs(4 * 60);
        const QDateTime ahead = now.addSecs(6 * 60);
        QVERIFY(!RecordRecent::isAhead(within, now));
        QVERIFY(RecordRecent::isAhead(ahead, now));
        QVERIFY(RecordRecent::newer(within, now, now));
        QVERIFY(!RecordRecent::newer(ahead, now, now));

        RecordHistoryTake current = finishedTake(QStringLiteral("now"), now, QStringLiteral("now"));
        RecordHistoryTake recent = finishedTake(QStringLiteral("recent"), now.addSecs(-60), QStringLiteral("recent"));
        RecordHistoryTake future = finishedTake(QStringLiteral("future"), ahead, QStringLiteral("future"));
        const RecordRecentLayout layout = RecordRecent::layout({future, recent, current}, {}, {}, 4, now);
        QCOMPARE(layout.rows.at(0).id, QStringLiteral("take:now"));
        QCOMPARE(layout.rows.at(1).id, QStringLiteral("take:recent"));
        QCOMPARE(layout.rows.at(2).id, QStringLiteral("take:future"));

        RecordHistoryTake old = finishedTake(QStringLiteral("old"), now.addDays(-10), QStringLiteral("old"));
        RecordRecoveredActivity activity;
        activity.takeId = QStringLiteral("old");
        activity.retriedAt = now.addSecs(30);
        const QHash<QString, QDateTime> pins = RecordRecent::pinsOf({activity});
        const RecordRecentLayout pinned = RecordRecent::layout({old, current}, {}, pins, 4, now);
        QCOMPARE(pinned.rows.at(0).id, QStringLiteral("take:old"));
        QCOMPARE(pinned.rows.at(0).whenUtc, activity.retriedAt);
    }

    void handleKey() {
        const QStringList ids{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
        const RecordRecent::KeyDecision down =
            RecordRecent::handleKey(Qt::Key_Down, Qt::NoModifier, ids, QString(), false);
        QVERIFY(down.handled);
        QVERIFY(down.selectionChanged);
        QCOMPARE(down.selectedId, QStringLiteral("a"));

        const RecordRecent::KeyDecision next =
            RecordRecent::handleKey(Qt::Key_Down, Qt::NoModifier, ids, QStringLiteral("a"), false);
        QCOMPARE(next.selectedId, QStringLiteral("b"));
        const RecordRecent::KeyDecision stay =
            RecordRecent::handleKey(Qt::Key_Down, Qt::NoModifier, ids, QStringLiteral("c"), false);
        QCOMPARE(stay.selectedId, QStringLiteral("c"));
        QVERIFY(!RecordRecent::handleKey(Qt::Key_Down, Qt::ControlModifier, ids, QStringLiteral("a"), true).handled);

        const RecordRecent::KeyDecision up =
            RecordRecent::handleKey(Qt::Key_Up, Qt::NoModifier, ids, QString(), false);
        QCOMPARE(up.selectedId, QStringLiteral("a"));
        QCOMPARE(RecordRecent::handleKey(Qt::Key_Up, Qt::NoModifier, ids, QStringLiteral("b"), false).selectedId,
                 QStringLiteral("a"));

        const RecordRecent::KeyDecision copy =
            RecordRecent::handleKey(Qt::Key_Return, Qt::NoModifier, ids, QStringLiteral("b"), true);
        QVERIFY(copy.handled);
        QVERIFY(copy.copy);
        QVERIFY(!RecordRecent::handleKey(Qt::Key_Return, Qt::NoModifier, ids, QStringLiteral("b"), false).handled);
        QVERIFY(!RecordRecent::handleKey(Qt::Key_Return, Qt::ShiftModifier, ids, QStringLiteral("b"), true).handled);

        const RecordRecent::KeyDecision open =
            RecordRecent::handleKey(Qt::Key_Space, Qt::NoModifier, ids, QStringLiteral("b"), false);
        QVERIFY(open.handled);
        QVERIFY(open.open);

        const RecordRecent::KeyDecision escape =
            RecordRecent::handleKey(Qt::Key_Escape, Qt::NoModifier, ids, QStringLiteral("b"), true);
        QVERIFY(escape.handled);
        QVERIFY(escape.selectedId.isEmpty());
        const RecordRecent::KeyDecision tab =
            RecordRecent::handleKey(Qt::Key_Tab, Qt::NoModifier, ids, QStringLiteral("b"), true);
        QVERIFY(!tab.handled);
        QVERIFY(tab.selectedId.isEmpty());

        const RecordRecent::KeyDecision ctrlC =
            RecordRecent::handleKey(Qt::Key_C, Qt::ControlModifier, ids, QStringLiteral("b"), true);
        QVERIFY(ctrlC.handled);
        QVERIFY(ctrlC.copy);
        QVERIFY(!RecordRecent::handleKey(Qt::Key_C, Qt::NoModifier, ids, QStringLiteral("b"), true).handled);
    }

    void statsAndLadder() {
        QCOMPARE(RecordStats::words(QStringLiteral("one two  three")), 3);
        QCOMPARE(RecordStats::counting(), QStringLiteral("Counting\u2026"));
        QCOMPARE(RecordStats::minutes(18).figure, QStringLiteral("18"));
        QCOMPARE(RecordStats::minutes(18).unit, QStringLiteral("min"));
        QCOMPARE(RecordStats::minutes(90).figure, QStringLiteral("1 h 30"));
        QCOMPARE(RecordStats::minutes(120).unit, QStringLiteral("h"));

        const QVector<RecordStatSlide> empty = RecordStats::slides({});
        QCOMPARE(empty.size(), 1);
        QCOMPARE(empty.at(0).figure, QStringLiteral("No words yet"));
        QVERIFY(!empty.at(0).shareable());
        QCOMPARE(empty.at(0).art(false), QStringLiteral("StatsArt-paper-words-today.jpg"));
        QCOMPARE(empty.at(0).art(true), QStringLiteral("StatsArt-night-words-today.jpg"));

        QVERIFY(!RecordLadder::pickFor(99).has_value());
        const std::optional<RecordLadder::Pick> gettysburg = RecordLadder::pickFor(544);
        QVERIFY(gettysburg.has_value());
        QCOMPARE(gettysburg->rung.id, QStringLiteral("gettysburg"));
        QCOMPARE(gettysburg->big, QStringLiteral("2 Gettysburg Addresses"));
        QCOMPARE(RecordLadder::multiple(2.0), QStringLiteral("2"));
        QCOMPARE(RecordLadder::multiple(12.4), QStringLiteral("12"));

        const QDateTime now = QDateTime::currentDateTime();
        RecordHistoryTake take = finishedTake(QStringLiteral("today"), QDateTime::currentDateTimeUtc(),
                                               QStringLiteral("hello world"));
        take.durationSeconds = 1;
        RecordStats::Stored stored;
        stored.words = 544;
        stored.hasWords = true;
        const RecordStats::Day day = RecordStats::compute({take}, now, {}, stored);
        QCOMPARE(day.words, 2);
        QCOMPARE(day.takes, 1);
        QCOMPARE(day.apps.size(), 1);
        QCOMPARE(day.apps.at(0).app, QStringLiteral("Slack"));
        QCOMPARE(day.lifetime, 544);
        QVERIFY(day.hasEverTaken);

        const QVector<RecordStatSlide> slides = RecordStats::slides(day, true);
        QCOMPARE(slides.size(), 3);
        QCOMPARE(slides.at(0).kind, RecordStatSlide::Kind::Today);
        QCOMPARE(slides.at(0).figure, QStringLiteral("2"));
        QCOMPARE(slides.at(1).kind, RecordStatSlide::Kind::TopApp);
        QCOMPARE(slides.at(1).figure, QStringLiteral("Slack"));
        QCOMPARE(slides.at(2).kind, RecordStatSlide::Kind::AllTime);
        QCOMPARE(slides.at(2).figure, QStringLiteral("544"));
        QCOMPARE(slides.at(2).comparison, QStringLiteral("2 Gettysburg Addresses"));
        QVERIFY(slides.at(2).shareable());
        QCOMPARE(slides.at(2).toVariantMap().value(QStringLiteral("rawName")).toString(), QStringLiteral("allTime"));

        RecordStats::Day counting = day;
        counting.lifetime.reset();
        const QVector<RecordStatSlide> pending = RecordStats::slides(counting, true);
        QCOMPARE(pending.last().figure, RecordStats::counting());
        QVERIFY(!pending.last().shareable());
    }

    void spaceBuilders() {
        const QDateTime nowLocal = QDateTime::currentDateTime();
        const QDateTime nowUtc = QDateTime::currentDateTimeUtc();
        RecordHistoryTake edit = finishedTake(QStringLiteral("edit"), nowUtc, QStringLiteral("fixed this"));
        edit.captureMode = QStringLiteral("edit");
        RecordHistoryTake yesterday = finishedTake(QStringLiteral("old"), nowUtc.addDays(-2), QStringLiteral("old edit"));
        yesterday.captureMode = QStringLiteral("edit");
        RecordHomeConversations conversations = RecordHomeConversations::none();
        conversations.turns = {nowUtc, nowUtc};
        conversations.editTurns = {nowUtc};
        conversations.usedHey = true;

        const RecordSpaceVoice voice = RecordSpaceBuilder::voice({edit, yesterday}, conversations, nowLocal);
        QCOMPARE(voice.edits, 2);
        QCOMPARE(voice.asks, 1);
        QVERIFY(voice.usedEdit);
        QVERIFY(voice.usedHey);
        QVERIFY(voice.everUsed());
        const RecordSpaceVoice unused = RecordSpaceBuilder::voice({yesterday}, RecordHomeConversations::none(), nowLocal);
        QCOMPARE(unused.edits, 0);
        QVERIFY(unused.usedEdit);

        const QStringList asks = RecordSpaceCopy::voiceAsks();
        QCOMPARE(asks.size(), 2);
        QCOMPARE(asks.at(0), QStringLiteral("Make this a short reply in Hindi"));
        RecordHowToKeys keys;
        keys.heyKivi = {QStringLiteral("Ctrl"), QStringLiteral("Win")};
        QCOMPARE(RecordSpaceCopy::voiceFirstLine(keys),
                 QStringLiteral("Select text, press Ctrl + Win and ask for changes"));
        QCOMPARE(RecordSpaceCopy::voiceFirstLine({}), QStringLiteral("Turn on the Hey Kivi key in Settings first."));

        const std::optional<QDateTime> parsed = RecordSpaceBuilder::parseDate(QStringLiteral("2026-03-19T10:00:00"));
        QVERIFY(parsed.has_value());
        QCOMPARE(*parsed, utcAt(QDate(2026, 3, 19), QTime(10, 0)));

        const QJsonObject forest = QJsonDocument::fromJson(
                                       R"({"trees":[{"node":{"id":"w1","canonical_words":"Namma Metro","state":"active","origin":"kivi","created_at":"2026-03-19T10:00:00"},"aliases":[{"heard_form":"nama metro","alias_source":"user","state":"active"},{"heard_form":"Namma Metro","alias_source":"user","state":"active"},{"heard_form":"skip","alias_source":"generated","state":"active"}],"children":[]}]})")
                                       .object();
        const QVector<RecordSpaceWord> built = RecordSpaceBuilder::words(RecordMemoryForest::fromJson(forest));
        QCOMPARE(built.size(), 1);
        QCOMPARE(built.at(0).text, QStringLiteral("Namma Metro"));
        QCOMPARE(built.at(0).heard, QStringLiteral("nama metro"));
        QVERIFY(built.at(0).learned);
        QCOMPARE(RecordSpaceCopy::firstHeard(built.at(0)), QStringLiteral("nama metro"));
        QCOMPARE(RecordSpaceCopy::fixTip(QStringLiteral("metro"), QStringLiteral("Namma Metro")),
                 QStringLiteral("Kivi heard \u201Cmetro\u201D and now writes Namma Metro"));
        QCOMPARE(RecordSpaceCopy::fixAccessibleName(QStringLiteral("metro"), QStringLiteral("Namma Metro")),
                 QStringLiteral("Kivi heard metro and writes Namma Metro"));

        RecordSpaceWord fresh = built.at(0);
        fresh.createdAtUtc = nowUtc.addDays(-1);
        RecordSpaceWord older = fresh;
        older.key = QStringLiteral("w2");
        older.text = QStringLiteral("Rhea");
        older.createdAtUtc = nowUtc.addDays(-10);
        const RecordSpaceWords dictionary = RecordSpaceBuilder::dictionary({fresh, older}, nowUtc);
        QCOMPARE(dictionary.total, 2);
        QCOMPARE(dictionary.newWords.size(), 1);
        QCOMPARE(dictionary.newWords.at(0).text, QStringLiteral("Namma Metro"));
        QCOMPARE(RecordSpaceCopy::mode(dictionary, false), RecordSpaceCopy::DictionaryMode::New);
        QCOMPARE(RecordSpaceCopy::mode(dictionary, true), RecordSpaceCopy::DictionaryMode::Empty);
        QCOMPARE(RecordSpaceCopy::dictionaryLabel(dictionary, false), QStringLiteral("Dictionary. 1 new word"));
        RecordSpaceWords seeded;
        seeded.total = 2;
        seeded.recentWords = {older};
        QVERIFY(RecordSpaceCopy::isSeeded(seeded));
        QCOMPARE(RecordSpaceCopy::mode(seeded, false), RecordSpaceCopy::DictionaryMode::Recent);

        RecordStylesSnapshot snapshot;
        RecordStylesPersona persona;
        persona.slug = QStringLiteral("work");
        persona.displayName = QStringLiteral("Work Messaging");
        snapshot.personas.append(persona);
        RecordStylesApp app;
        app.bundleId = QStringLiteral("slack.exe");
        app.name = QStringLiteral("Slack");
        app.personaSlug = QStringLiteral("work");
        snapshot.apps.append(app);
        RecordTakeStyle tracked;
        tracked.personaSlug = QStringLiteral("work");
        tracked.appKey = QStringLiteral("slack.exe");
        const RecordSpaceStyles styles = RecordSpaceBuilder::styles(snapshot, {tracked});
        QVERIFY(styles.loaded);
        QVERIFY(RecordSpaceCopy::stylesToday(styles));
        QCOMPARE(styles.rows.size(), 1);
        QCOMPARE(styles.rows.at(0).style, QStringLiteral("Work messaging"));
        QCOMPARE(styles.rows.at(0).takes, 1);
        QCOMPARE(RecordSpaceCopy::stylesLabel(styles), QStringLiteral("Styles. 1 style today"));
        QCOMPARE(RecordSpaceCopy::soundLine(styles,
                                            [&](const QString &key) { return RecordSpaceBuilder::appLabel(&snapshot, key); }),
                 QStringLiteral("Work messaging in Slack"));
        QVERIFY(!RecordSpaceBuilder::styles(std::nullopt, {}).loaded);
        QCOMPARE(RecordSpaceBuilder::slotOrder().at(0), QStringLiteral("Work Messaging"));
        QCOMPARE(RecordSpaceBuilder::slotColorKey(1), QStringLiteral("email"));
        QCOMPARE(RecordSpaceBuilder::styleTitleFor(QStringLiteral("Email"), QStringLiteral("standard")),
                 QStringLiteral("professional"));
    }

    void presentationLabels() {
        const QList<QPair<QString, QString>> labels = {
            {QStringLiteral("slack"), QStringLiteral("Slack")},
            {QStringLiteral("code"), QStringLiteral("Visual Studio Code")},
            {QStringLiteral("com.openai.chat"), QStringLiteral("ChatGPT")},
            {QStringLiteral("chatgpt"), QStringLiteral("ChatGPT")},
            {QStringLiteral("com.tinyspeck.slackmacgap"), QStringLiteral("Slack")},
            {QStringLiteral("discord"), QStringLiteral("Discord")},
            {QStringLiteral("com.hnc.discord"), QStringLiteral("Discord")},
            {QStringLiteral("com.discord.discord"), QStringLiteral("Discord")},
            {QStringLiteral("com.discordapp.discord"), QStringLiteral("Discord")},
            {QStringLiteral("claude"), QStringLiteral("Claude")},
            {QStringLiteral("com.anthropic.claudefordesktop"), QStringLiteral("Claude")},
            {QStringLiteral("vscode"), QStringLiteral("Visual Studio Code")},
            {QStringLiteral("visual studio code"), QStringLiteral("Visual Studio Code")},
            {QStringLiteral("com.microsoft.vscode"), QStringLiteral("Visual Studio Code")},
            {QStringLiteral("brave"), QStringLiteral("Brave Browser")},
            {QStringLiteral("brave-browser"), QStringLiteral("Brave Browser")},
            {QStringLiteral("brave browser"), QStringLiteral("Brave Browser")},
            {QStringLiteral("com.brave.browser"), QStringLiteral("Brave Browser")},
            {QStringLiteral("brave web browser"), QStringLiteral("Brave Browser")},
            {QStringLiteral("chrome"), QStringLiteral("Google Chrome")},
            {QStringLiteral("google chrome"), QStringLiteral("Google Chrome")},
            {QStringLiteral("google-chrome"), QStringLiteral("Google Chrome")},
            {QStringLiteral("com.google.chrome"), QStringLiteral("Google Chrome")},
            {QStringLiteral("com.sarvam.kivi"), QStringLiteral("Kivi")},
            {QStringLiteral("kivi"), QStringLiteral("Kivi")},
            {QStringLiteral("kivi.app"), QStringLiteral("Kivi")},
            {QStringLiteral("ai.sarvam.kivi"), QStringLiteral("Kivi")},
            {QStringLiteral("kivi.app.exe"), QStringLiteral("Kivi")},
            {QStringLiteral("microsoft excel"), QStringLiteral("Microsoft Excel")},
            {QStringLiteral("excel"), QStringLiteral("Microsoft Excel")},
            {QStringLiteral("com.microsoft.excel"), QStringLiteral("Microsoft Excel")},
            {QStringLiteral("word"), QStringLiteral("Microsoft Word")},
            {QStringLiteral("com.microsoft.word"), QStringLiteral("Microsoft Word")},
            {QStringLiteral("microsoft word"), QStringLiteral("Microsoft Word")},
            {QStringLiteral("microsoft powerpoint"), QStringLiteral("Microsoft PowerPoint")},
            {QStringLiteral("powerpoint"), QStringLiteral("Microsoft PowerPoint")},
            {QStringLiteral("com.microsoft.powerpoint"), QStringLiteral("Microsoft PowerPoint")},
            {QStringLiteral("copilot"), QStringLiteral("Microsoft Copilot")},
            {QStringLiteral("microsoft copilot"), QStringLiteral("Microsoft Copilot")},
            {QStringLiteral("windowsterminal"), QStringLiteral("Windows Terminal")},
            {QStringLiteral("wt.exe"), QStringLiteral("Windows Terminal")},
            {QStringLiteral("windows terminal"), QStringLiteral("Windows Terminal")},
            {QStringLiteral("windows powershell"), QStringLiteral("Windows PowerShell")},
            {QStringLiteral("powershell"), QStringLiteral("Windows PowerShell")},
            {QStringLiteral("pwsh"), QStringLiteral("PowerShell")},
            {QStringLiteral("file explorer"), QStringLiteral("File Explorer")},
            {QStringLiteral("explorer"), QStringLiteral("File Explorer")},
            {QStringLiteral("windows explorer"), QStringLiteral("File Explorer")},
            {QStringLiteral("whatsapp"), QStringLiteral("WhatsApp")},
            {QStringLiteral("net.whatsapp.whatsapp"), QStringLiteral("WhatsApp")},
            {QStringLiteral("microsoft teams"), QStringLiteral("Microsoft Teams")},
            {QStringLiteral("teams"), QStringLiteral("Microsoft Teams")},
            {QStringLiteral("com.microsoft.teams"), QStringLiteral("Microsoft Teams")},
            {QStringLiteral("com.microsoft.teams2"), QStringLiteral("Microsoft Teams")},
            {QStringLiteral("ms-teams"), QStringLiteral("Microsoft Teams")},
            {QStringLiteral("outlook"), QStringLiteral("Microsoft Outlook")},
            {QStringLiteral("microsoft outlook"), QStringLiteral("Microsoft Outlook")},
            {QStringLiteral("com.microsoft.outlook"), QStringLiteral("Microsoft Outlook")},
            {QStringLiteral("signal"), QStringLiteral("Signal")},
            {QStringLiteral("org.whispersystems.signal-desktop"), QStringLiteral("Signal")},
            {QStringLiteral("msedge"), QStringLiteral("Microsoft Edge")},
            {QStringLiteral("microsoft edge"), QStringLiteral("Microsoft Edge")},
            {QStringLiteral("com.microsoft.edgemac"), QStringLiteral("Microsoft Edge")},
            {QStringLiteral("notepad"), QStringLiteral("Notepad")},
        };
        for (const auto &label : labels)
            QCOMPARE(RecordCopy::appLabel(label.first, QString()), label.second);
        QCOMPARE(RecordCopy::appLabel(QStringLiteral("/usr/bin/code"), QString()),
                 QStringLiteral("Visual Studio Code"));
        QCOMPARE(RecordCopy::appLabel(QStringLiteral("slack"), QStringLiteral("Custom")), QStringLiteral("Slack"));
        QCOMPARE(RecordCopy::appLabel(QStringLiteral("firefox"), QString()), QStringLiteral("firefox"));
    }

    void expandedRetryCap() {
        QCOMPARE(RecordRecent::RetryRowsShown, 20);
        const QDateTime now = utcAt(QDate(2026, 3, 20), QTime(12, 0));
        QVector<RecordFailedTake> failed;
        for (int i = 0; i < RecordRecent::RetryRowsShown + 1; ++i)
            failed.append(failedTake(QString::number(i), now.addSecs(-i), true));
        const QDateTime since = now.addDays(-RecordRecent::RetryWindowDays);
        const RecordRecentLayout layout = RecordRecent::layout({}, failed, {}, RecordRecent::RecentRows, now, since);
        QCOMPARE(layout.toRetry.size(), RecordRecent::RetryRowsShown + 1);
        const QVariantMap view = RecordRecent::view(layout, now.toLocalTime(), false);
        QCOMPARE(view.value(QStringLiteral("summaryCount")).toInt(), RecordRecent::RetryRowsShown + 1);
        QCOMPARE(view.value(QStringLiteral("retryRows")).toList().size(), RecordRecent::RetryRowsShown);
        QCOMPARE(view.value(QStringLiteral("retryOverflow")).toInt(), 1);
    }

    void retryAllOutsideWindow() {
        const QDateTime now = utcAt(QDate(2026, 3, 20), QTime(12, 0));
        const QDateTime since = now.addDays(-RecordRecent::RetryWindowDays);
        RecordFailedTake recent = failedTake(QStringLiteral("recent"), now.addSecs(-30), true);
        RecordFailedTake recentBusy = failedTake(QStringLiteral("recent-busy"), now.addSecs(-60), true);
        RecordFailedTake old = failedTake(QStringLiteral("old"), now.addDays(-3), true);
        RecordFailedTake older = failedTake(QStringLiteral("older"), now.addDays(-8), true);
        RecordFailedTake oldBusy = failedTake(QStringLiteral("old-busy"), now.addDays(-4), true);
        RecordFailedTake blocked = failedTake(QStringLiteral("blocked"), now.addDays(-9), false);

        const RecordRecentLayout layout = RecordRecent::layout(
            {}, {recent, recentBusy, old, older, oldBusy, blocked}, {}, RecordRecent::RecentRows, now, since);
        QCOMPARE(layout.toRetry.size(), 2);
        QStringList retryIds;
        for (const RecordRecentRow &row : layout.toRetry)
            retryIds.append(row.failed.key);
        QCOMPARE(retryIds, QStringList({QStringLiteral("recent"), QStringLiteral("recent-busy")}));

        QHash<QString, TakeRetryStage> stages;
        stages.insert(recentBusy.effectiveKey(), TakeRetryStage::Retrying);
        stages.insert(oldBusy.effectiveKey(), TakeRetryStage::Waiting);
        const QVariantMap view = RecordRecent::view(layout, now.toLocalTime(), false, stages);
        QCOMPARE(view.value(QStringLiteral("summaryCount")).toInt(), 2);
        QCOMPARE(view.value(QStringLiteral("retryAllCount")).toInt(), 3);
    }

    void blankConversationCopy() {
        const QDateTime now = utcAt(QDate(2026, 3, 20), QTime(12, 0));
        RecordConversation blank;
        blank.conversationId = QStringLiteral("blank");
        blank.conversationCopyText = QString(QLatin1String(""));
        blank.conversationStatusText = QStringLiteral("should not show");
        blank.createdAt = now;
        blank.exePath = QStringLiteral("slack.exe");
        QVERIFY(!blank.conversationCopyText.isNull());
        QVERIFY(blank.conversationCopyText.isEmpty());

        RecordConversation muted;
        muted.conversationId = QStringLiteral("muted");
        muted.conversationCopyText = QString();
        muted.createdAt = now.addSecs(-60);
        muted.exePath = QStringLiteral("slack.exe");
        QVERIFY(muted.conversationCopyText.isNull());

        const RecordRecentLayout layout =
            RecordRecent::layout({}, {}, {}, RecordRecent::RecentRows, now, {}, {blank, muted});
        const QVariantMap view = RecordRecent::view(layout, now.toLocalTime(), false);
        const QVariantMap blankRow = rowById(view.value(QStringLiteral("rows")).toList(), QStringLiteral("conversation:blank"));
        const QVariantMap mutedRow = rowById(view.value(QStringLiteral("rows")).toList(), QStringLiteral("conversation:muted"));
        QVERIFY(!blankRow.isEmpty());
        QVERIFY(!mutedRow.isEmpty());

        QCOMPARE(blankRow.value(QStringLiteral("muted")).toBool(), false);
        QCOMPARE(blankRow.value(QStringLiteral("preview")).toString(), QString());
        QCOMPARE(blankRow.value(QStringLiteral("copyable")).toBool(), true);
        QCOMPARE(blankRow.value(QStringLiteral("copyText")).toString(), QString());

        QCOMPARE(mutedRow.value(QStringLiteral("muted")).toBool(), true);
        QCOMPARE(mutedRow.value(QStringLiteral("copyable")).toBool(), false);
        QCOMPARE(mutedRow.value(QStringLiteral("preview")).toString(),
                 QStringLiteral("Kivi couldn’t finish this one."));
    }
};

QTEST_GUILESS_MAIN(RecordLogicTests)
#include "record_logic_tests.moc"
