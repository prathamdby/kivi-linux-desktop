#include <QDateTime>
#include <QTimeZone>
#include <QtTest>

#include "ui/models/appnames.h"
#include "ui/models/dates.h"
#include "ui/models/recentkeys.h"
#include "ui/models/recentlayout.h"
#include "ui/models/recentrows.h"
#include "ui/models/retrycopy.h"
#include "ui/models/text.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;

namespace {

QDateTime utcAt(const QDate &date, const QTime &time) {
    return QDateTime(date, time, QTimeZone::UTC);
}

QDateTime localAt(const QDate &date, const QTime &time) {
    return QDateTime(date, time, QTimeZone::systemTimeZone());
}

const QDateTime kNow = utcAt(QDate(2026, 3, 20), QTime(12, 0));

RecentFinished finished(const QString &id, const QDateTime &when, const QString &text) {
    RecentFinished take;
    take.id = id;
    take.atUtc = when;
    take.text = text;
    take.appId = u"slack"_s;
    take.appName = u"Slack"_s;
    return take;
}

RecentUnfinished failed(const QString &id, const QDateTime &when, bool canRetry) {
    RecentUnfinished take;
    take.id = id;
    take.atUtc = when;
    take.canRetry = canRetry;
    take.formattedText = u"saved "_s + id;
    take.appId = u"slack"_s;
    take.appName = u"Slack"_s;
    return take;
}

RecentConversation talk(const QString &id, const QDateTime &when, const QString &reply) {
    RecentConversation conversation;
    conversation.id = id;
    conversation.atUtc = when;
    conversation.copyText = reply;
    conversation.appName = u"Slack"_s;
    return conversation;
}

QStringList idsOf(const QVector<RecentItem> &items) {
    QStringList ids;
    for (const RecentItem &item : items)
        ids.append(item.id);
    return ids;
}

RecentLayout::Board boardOf(const QVector<RecentFinished> &takes, const QVector<RecentUnfinished> &unfinished = {},
                            const Conversations &conversations = {}, const QHash<QString, QDateTime> &pins = {}) {
    return RecentLayout::layout(takes, unfinished, conversations, pins, kNow);
}

RecentItem itemOf(const RecentFinished &take) {
    return boardOf({take}).rows.at(0);
}

RecentItem itemOf(const RecentUnfinished &take) {
    const RecentLayout::Board board = boardOf({}, {take});
    return board.rows.isEmpty() ? board.toRetry.at(0) : board.rows.at(0);
}

RecentItem itemOf(const RecentConversation &conversation) {
    Conversations conversations;
    conversations.recent = {conversation};
    return boardOf({}, {}, conversations).rows.at(0);
}

RecentRowLook lookOf(const RecentItem &item, RetryStage stage = RetryStage::None, bool retryingAll = false) {
    const QDateTime now = localAt(QDate(2026, 3, 20), QTime(18, 0));
    return RecentRows::look(item, now, stage, false, false, retryingAll);
}

QVariantMap mapOf(const RecentItem &item) {
    return recentRowMap(lookOf(item));
}

QString value(const QVariantMap &row, const char *key) {
    return row.value(QLatin1String(key)).toString();
}

RetryFacts factsWith(const QString &saved, bool canRetry = true) {
    RetryFacts facts;
    facts.canRetry = canRetry;
    facts.savedText = saved;
    return facts;
}

RecentKeyDecision press(int key, Qt::KeyboardModifiers modifiers, const QString &selected, bool hasCopy = true) {
    return RecentKeys::decide(key, modifiers, {u"a"_s, u"b"_s, u"c"_s}, selected, hasCopy);
}

} // namespace

class RecentTests : public QObject {
    Q_OBJECT

private slots:
    void unfinishedStatusMatchesTheThreeNames() {
        QVERIFY(RecentLayout::unfinishedStatus(u"rawOnly"_s));
        QVERIFY(RecentLayout::unfinishedStatus(u"recovered"_s));
        QVERIFY(RecentLayout::unfinishedStatus(u"audioPending"_s));
        QVERIFY(!RecentLayout::unfinishedStatus(u"retried"_s));
        QVERIFY(!RecentLayout::unfinishedStatus(u"RawOnly"_s));
        QCOMPARE(RecentLayout::recentRows, 4);
        QCOMPARE(RecentLayout::retryRowsShown, 20);
        QCOMPARE(RecentLayout::retryWindowDays, 2);
        QCOMPARE(RecentLayout::clockSlackMinutes, 5);
    }

    void layoutOrdersRowsAndKeepsRetryAllOutsideTheWindow() {
        QVector<RecentFinished> takes;
        for (int i = 0; i < 6; ++i)
            takes.append(finished(QString::number(i), kNow.addSecs(-i * 60), u"word"_s));
        const RecentUnfinished retryable = failed(u"0"_s, kNow.addSecs(-30), true);
        const RecentUnfinished stale = failed(u"stale"_s, kNow.addDays(-3), true);
        const RecentUnfinished kept = failed(u"kept"_s, kNow.addDays(-1), true);
        const RecentUnfinished dropped = failed(u"dropped"_s, kNow, false);

        const RecentLayout::Board board = boardOf(takes, {retryable, stale, kept, dropped});

        QCOMPARE(idsOf(board.toRetry), QStringList({u"failed:0"_s, u"failed:kept"_s}));
        QVERIFY(board.toRetry.at(0).toRetry);
        QCOMPARE(idsOf(board.rows), QStringList({u"failed:dropped"_s, u"take:1"_s, u"take:2"_s, u"take:3"_s}));
        QCOMPARE(board.retryAll.size(), 3);
        QCOMPARE(board.retryAll.at(1).id, u"stale"_s);
    }

    void takesThatDidNotFinishAreNotListed() {
        QVector<RecentFinished> takes;
        for (const QString &status : {u"rawOnly"_s, u"recovered"_s, u"audioPending"_s, u"complete"_s}) {
            RecentFinished take = finished(status, kNow, u"words"_s);
            take.status = status;
            takes.append(take);
        }
        QCOMPARE(idsOf(boardOf(takes).rows), QStringList({u"take:complete"_s}));
    }

    void aFailedTakeOrAConversationStandsForItsTake() {
        RecentFinished sameTake = finished(u"take"_s, kNow, u"words"_s);
        RecentFinished sameCapture = finished(u"other"_s, kNow, u"words"_s);
        sameCapture.captureId = u"capture"_s;
        RecentFinished opening = finished(u"opening"_s, kNow, u"words"_s);
        opening.captureId = u"opened"_s;
        RecentFinished kept = finished(u"capture"_s, kNow, u"words"_s);
        RecentUnfinished broken = failed(u"take"_s, kNow, false);
        broken.captureId = u"capture"_s;
        Conversations conversations;
        conversations.openings = {u"opened"_s};

        const RecentLayout::Board board = boardOf({sameTake, sameCapture, opening, kept}, {broken}, conversations);

        QCOMPARE(idsOf(board.rows), QStringList({u"take:capture"_s, u"failed:capture"_s}));
    }

    void clockSlackSortsAFutureClockAfterNow() {
        const RecentFinished current = finished(u"now"_s, kNow, u"now"_s);
        const RecentFinished recent = finished(u"recent"_s, kNow.addSecs(-60), u"recent"_s);
        const RecentFinished future = finished(u"future"_s, kNow.addSecs(6 * 60), u"future"_s);
        QCOMPARE(idsOf(boardOf({future, recent, current}).rows),
                 QStringList({u"take:now"_s, u"take:recent"_s, u"take:future"_s}));

        const RecentFinished soon = finished(u"soon"_s, kNow.addSecs(4 * 60), u"soon"_s);
        QCOMPARE(boardOf({soon, current}).rows.at(0).id, u"take:soon"_s);
    }

    void aRetriedTakeIsPinnedByTakeOrCaptureId() {
        const QDateTime retriedAt = kNow.addSecs(30);
        const QHash<QString, QDateTime> pins =
            RecentLayout::pins({{u"old"_s, {}, retriedAt}, {{}, u"cap"_s, retriedAt}});
        const RecentFinished byTake = finished(u"old"_s, kNow.addDays(-10), u"words"_s);
        RecentFinished byCapture = finished(u"older"_s, kNow.addDays(-11), u"words"_s);
        byCapture.captureId = u"cap"_s;
        const RecentFinished current = finished(u"now"_s, kNow, u"words"_s);

        const RecentLayout::Board board = boardOf({current, byTake, byCapture}, {}, {}, pins);

        QCOMPARE(idsOf(board.rows), QStringList({u"take:old"_s, u"take:older"_s, u"take:now"_s}));
        QCOMPARE(board.rows.at(0).atUtc, retriedAt);
        const QDateTime now = localAt(QDate(2026, 3, 20), QTime(18, 0));
        QCOMPARE(RecentRows::look(board.rows.at(0), now, RetryStage::None, false, false).time,
                 recordRowTime(kNow.addDays(-10).toLocalTime(), now));
    }

    void rowIdsComeFromTheTakeThenTheCapture() {
        RecentFinished take = finished({}, kNow, u"words"_s);
        QCOMPARE(itemOf(take).id, u"take:%1"_s.arg(kNow.toMSecsSinceEpoch()));
        take.captureId = u"cap"_s;
        QCOMPARE(itemOf(take).id, u"take:cap"_s);
        RecentUnfinished broken = failed(u"t"_s, kNow, false);
        QCOMPARE(itemOf(broken).id, u"failed:t"_s);
        broken.captureId = u"cap"_s;
        QCOMPARE(itemOf(broken).id, u"failed:cap"_s);
        QCOMPARE(itemOf(talk(u"c"_s, kNow, u"reply"_s)).id, u"conversation:c"_s);
    }

    void theRetryGroupShowsTwentyAndLeavesTheRestToHistory() {
        QVector<RecentUnfinished> broken;
        for (int i = 0; i < RecentLayout::retryRowsShown + 1; ++i)
            broken.append(failed(QString::number(i), kNow.addSecs(-i), true));
        const RecentLayout::Board board = boardOf({}, broken);
        QCOMPARE(board.toRetry.size(), RecentLayout::retryRowsShown + 1);
        QCOMPARE(board.retryRows().size(), RecentLayout::retryRowsShown);
        QCOMPARE(board.retriesInHistory(), 1);
        QCOMPARE(boardOf({}, {broken.at(0)}).retriesInHistory(), 0);
    }

    void aZeroLimitHidesRows() {
        const QVector<RecentFinished> takes{finished(u"a"_s, kNow, u"a"_s)};
        QVERIFY(RecentLayout::layout(takes, {}, {}, {}, kNow, 0).rows.isEmpty());
        QVERIFY(RecentLayout::layout(takes, {}, {}, {}, kNow, -1).rows.isEmpty());
    }

    void retryAllCountsEveryRetryableTakeNotAlreadyRetrying() {
        const QVector<RecentUnfinished> broken{
            failed(u"recent"_s, kNow, true),           failed(u"busy"_s, kNow, true),
            failed(u"old"_s, kNow.addDays(-3), true),  failed(u"older"_s, kNow.addDays(-8), true),
            failed(u"queued"_s, kNow.addDays(-4), true), failed(u"blocked"_s, kNow.addDays(-9), false)};
        const RecentLayout::Board board = boardOf({}, broken);
        QCOMPARE(board.toRetry.size(), 2);
        QCOMPARE(RecentLayout::retryAllCount(board.retryAll), 5);
        QCOMPARE(RecentLayout::retryAllCount(board.retryAll, {u"busy"_s, u"queued"_s}), 3);
    }

    void arrowsMoveTheSelection() {
        QCOMPARE(press(Qt::Key_Down, Qt::NoModifier, {}).selectedId, u"a"_s);
        QCOMPARE(press(Qt::Key_Down, Qt::NoModifier, u"a"_s).selectedId, u"b"_s);
        QCOMPARE(press(Qt::Key_Down, Qt::NoModifier, u"c"_s).selectedId, u"c"_s);
        QCOMPARE(press(Qt::Key_Down, Qt::KeypadModifier, u"a"_s).selectedId, u"b"_s);
        QCOMPARE(press(Qt::Key_Up, Qt::NoModifier, {}).selectedId, u"a"_s);
        QCOMPARE(press(Qt::Key_Up, Qt::NoModifier, u"b"_s).selectedId, u"a"_s);
        QVERIFY(press(Qt::Key_Down, Qt::NoModifier, {}).handled);
        QVERIFY(!press(Qt::Key_Down, Qt::ControlModifier, u"a"_s).handled);
        QVERIFY(!press(Qt::Key_Up, Qt::ControlModifier, u"a"_s).handled);
        QVERIFY(!RecentKeys::decide(Qt::Key_Down, Qt::NoModifier, {}, {}, false).handled);
    }

    void returnEnterAndControlCCopyTheSelection() {
        QVERIFY(press(Qt::Key_Return, Qt::NoModifier, u"b"_s).copy);
        QVERIFY(press(Qt::Key_Enter, Qt::KeypadModifier, u"b"_s).copy);
        QVERIFY(press(Qt::Key_C, Qt::ControlModifier, u"b"_s).copy);
        QVERIFY(press(Qt::Key_C, Qt::ControlModifier, u"b"_s).handled);
        QVERIFY(!press(Qt::Key_Return, Qt::ShiftModifier, u"b"_s).handled);
        QVERIFY(!press(Qt::Key_Return, Qt::NoModifier, u"b"_s, false).handled);
        QVERIFY(!press(Qt::Key_Return, Qt::NoModifier, {}).handled);
        QVERIFY(!press(Qt::Key_C, Qt::NoModifier, u"b"_s).handled);
        QVERIFY(!press(Qt::Key_C, Qt::ControlModifier, u"b"_s, false).handled);
    }

    void spaceOpensTheSelection() {
        QVERIFY(press(Qt::Key_Space, Qt::NoModifier, u"b"_s, false).open);
        QVERIFY(!press(Qt::Key_Space, Qt::ControlModifier, u"b"_s).handled);
        QVERIFY(!press(Qt::Key_Space, Qt::NoModifier, {}).handled);
    }

    void escapeClearsTheSelection() {
        const RecentKeyDecision escape = press(Qt::Key_Escape, Qt::NoModifier, u"b"_s);
        QVERIFY(escape.handled);
        QVERIFY(escape.selectionChanged);
        QVERIFY(escape.selectedId.isEmpty());
        QVERIFY(!press(Qt::Key_Escape, Qt::NoModifier, {}).handled);
    }

    void tabAndShiftTabClearTheSelectionAndMoveOn() {
        for (const auto &[key, modifiers] : {std::pair(Qt::Key_Tab, Qt::NoModifier),
                                             std::pair(Qt::Key_Backtab, Qt::ShiftModifier)}) {
            const RecentKeyDecision tab = press(key, modifiers, u"b"_s);
            QVERIFY(!tab.handled);
            QVERIFY(tab.selectionChanged);
            QVERIFY(tab.selectedId.isEmpty());
        }
    }

    void retrySentencesFollowTheStage() {
        RetryFacts facts = factsWith(u"saved k"_s);
        const RetryRowText saved = RetryCopy::recordRow(facts, RetryStage::None);
        QCOMPARE(shown(saved.title), u"We couldn\u2019t finish this take."_s);
        QCOMPARE(shown(saved.line), u"saved k"_s);

        const RetryRowText automatic = RetryCopy::recordRow(facts, RetryStage::RetryingAutomatically);
        QCOMPARE(shown(automatic.title), u"Kivi is trying this take again"_s);
        QCOMPARE(shown(automatic.line), u"Retrying once on its own. Sending your recording\u2026"_s);
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::Waiting).title), u"Waiting to retry this take"_s);
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::Waiting).line),
                 u"It starts when the take being retried now finishes."_s);
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::Retrying).line), u"Sending your recording\u2026"_s);

        facts.stillFailed = true;
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::None).title),
                 u"Still couldn\u2019t finish this take."_s);
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::None).line), u"Try again in a moment."_s);
        facts.offline = true;
        const RetryRowText offline = RetryCopy::recordRow(facts, RetryStage::None);
        QCOMPARE(shown(offline.title), u"Still couldn\u2019t finish. You\u2019re offline."_s);
        QCOMPARE(shown(offline.line), u"Retry when you\u2019re back online."_s);
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::Retrying).title), u"Retrying this take"_s);

        facts = {};
        const RetryRowText empty = RetryCopy::recordRow(facts, RetryStage::None);
        QCOMPARE(shown(empty.title), u"Nothing was recorded in this take."_s);
        QCOMPARE(shown(empty.line), u"There\u2019s nothing to try again with."_s);
        facts.canRetry = true;
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::None).line),
                 u"Your recording is safe on this PC. Retry to get the words."_s);

        facts = {};
        facts.partialRecording = true;
        facts.audioDescription = u"partial recording"_s;
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::None).line), facts.audioDescription);
        facts.partialRecording = false;
        facts.incompleteAudio = true;
        facts.audioDescription = u"incomplete recording"_s;
        QCOMPARE(shown(RetryCopy::recordRow(facts, RetryStage::None).line), facts.audioDescription);

        QVERIFY(RetryCopy::chip(RetryStage::None).isEmpty());
        QCOMPARE(shown(RetryCopy::chip(RetryStage::Waiting)), u"Waiting"_s);
        QCOMPARE(shown(RetryCopy::chip(RetryStage::Retrying)), u"Retrying"_s);
        QCOMPARE(shown(RetryCopy::chip(RetryStage::RetryingAutomatically)), u"Retrying"_s);
    }

    void retryAllAndSummarySentences() {
        QCOMPARE(shown(RetryCopy::retryAllProgress(0, 3)), u"Retrying 1 of 3"_s);
        QCOMPARE(shown(RetryCopy::retryAllProgress(5, 3)), u"Retrying 3 of 3"_s);
        QCOMPARE(shown(RetryCopy::retryAllTooltip(1)), u"1 take to retry"_s);
        QCOMPARE(shown(RetryCopy::retryAllTooltip(4)), u"4 takes to retry"_s);
        QCOMPARE(shown(RetryCopy::retryAllSummary(1, 0)), u"It\u2019s back in Recent."_s);
        QCOMPARE(shown(RetryCopy::retryAllSummary(2, 0)), u"All 2 are back in Recent."_s);
        QCOMPARE(shown(RetryCopy::retryAllSummary(1, 1)), u"1 take is back in Recent. 1 still couldn\u2019t finish."_s);
        QCOMPARE(shown(RetryCopy::retryAllSummary(3, 2)),
                 u"3 takes are back in Recent. 2 still couldn\u2019t finish."_s);
        QCOMPARE(shown(RetryCopy::offlineBadge()), u"Offline"_s);
        QCOMPARE(shown(RetryCopy::offlineBadgeTooltip()),
                 u"Takes stay on this PC. Retry them when you\u2019re back online."_s);
        QCOMPARE(shown(RetryCopy::summaryTitle(1)), u"1 take to retry"_s);
        QCOMPARE(shown(RetryCopy::summaryTitle(100000)), u"1,00,000 takes to retry"_s);
        QCOMPARE(shown(RetryCopy::summaryLine(false)), u"Kivi kept what you said."_s);
        QCOMPARE(shown(RetryCopy::summaryLine(true)), u"Retry when you\u2019re back online."_s);
        QCOMPARE(shown(RetryCopy::moreTitle(1000)), u"1,000 more in History"_s);
        QCOMPARE(shown(RetryCopy::toggleTitle(false, 1)), u"View"_s);
        QCOMPARE(shown(RetryCopy::toggleTitle(false, 2)), u"View all"_s);
        QCOMPARE(shown(RetryCopy::toggleTitle(true, 2)), u"Hide"_s);
    }

    void historySentences() {
        RetryFacts facts;
        QVERIFY(RetryCopy::historyStatus(facts, RetryStage::None).isEmpty());
        QCOMPARE(shown(RetryCopy::historyStatus(facts, RetryStage::Waiting)),
                 u"Waiting to retry. It starts when the take being retried now finishes."_s);
        QCOMPARE(shown(RetryCopy::historyStatus(facts, RetryStage::Retrying)),
                 u"Retrying \u00b7 sending your recording\u2026"_s);
        QCOMPARE(shown(RetryCopy::historyStatus(facts, RetryStage::RetryingAutomatically)),
                 u"Kivi is trying this again on its own \u00b7 sending your recording\u2026"_s);
        QCOMPARE(shown(RetryCopy::historyLine(facts)),
                 u"Kivi couldn\u2019t finish this take, and no audio was kept to try again."_s);
        facts.canRetry = true;
        QCOMPARE(shown(RetryCopy::historyLine(facts)), u"Kivi couldn\u2019t finish this take."_s);
        facts.stillFailed = true;
        QCOMPARE(shown(RetryCopy::historyLine(facts)),
                 u"Still couldn\u2019t finish. Check your internet, then try again."_s);
    }

    void aFinishedRowShowsItsWordsOnOneLine() {
        RecentFinished take = finished(u"done"_s, localAt(QDate(2026, 3, 20), QTime(9, 5)), u"  hello\nworld  "_s);
        take.captureId = u"cap"_s;
        take.appName = u"Custom"_s;
        const QVariantMap row = mapOf(itemOf(take));
        QCOMPARE(value(row, "kind"), u"finished"_s);
        QCOMPARE(value(row, "app"), u"Custom"_s);
        QCOMPARE(value(row, "appId"), u"slack"_s);
        QCOMPARE(value(row, "text"), u"hello world"_s);
        QCOMPARE(value(row, "copyText"), u"  hello\nworld  "_s);
        QVERIFY(row.value(u"copyable"_s).toBool());
        QCOMPARE(value(row, "captureId"), u"cap"_s);
        QCOMPARE(value(row, "time"), u"9:05\u202FAM"_s);
        QVERIFY(value(row, "timeTip").isEmpty());
        QVERIFY(!row.value(u"muted"_s).toBool());
        QVERIFY(value(row, "badge").isEmpty());
        QVERIFY(value(row, "mark").isEmpty());
        QVERIFY(!row.value(u"showsRetry"_s).toBool());
        QVERIFY(!row.value(u"showsClear"_s).toBool());
        QCOMPARE(value(row, "accessibleName"), u"Custom, 9:05\u202FAM, hello world"_s);
    }

    void aFinishedRowFallsBackToTheRawWords() {
        RecentFinished take = finished(u"done"_s, kNow, {});
        take.rawText = u"raw words"_s;
        QCOMPARE(value(mapOf(itemOf(take)), "copyText"), u"raw words"_s);
    }

    void aRowWithoutWordsSaysSoAndCopiesNothing() {
        const QVariantMap row = mapOf(itemOf(finished(u"empty"_s, kNow, u"  "_s)));
        QVERIFY(row.value(u"muted"_s).toBool());
        QVERIFY(!row.value(u"copyable"_s).toBool());
        QCOMPARE(value(row, "text"), u"No words in this take."_s);
        QVERIFY(!value(row, "accessibleName").contains(u"No words"_s));
    }

    void aRetriedTakeCarriesItsBadge() {
        RecentFinished take = finished(u"done"_s, kNow, u"words"_s);
        take.status = u"retried"_s;
        const QVariantMap row = mapOf(itemOf(take));
        QCOMPARE(value(row, "badge"), u"Retried"_s);
        QCOMPARE(value(row, "badgeTip"),
                 u"Kivi couldn\u2019t finish this take at first. It was retried and is done now."_s);
        QVERIFY(value(row, "accessibleName").contains(u", retried, words"_s));
    }

    void aVoiceEditTakeIsMarked() {
        RecentFinished take = finished(u"done"_s, kNow, u"words"_s);
        take.mode = RecentMode::Edit;
        QCOMPARE(value(mapOf(itemOf(take)), "mark"), u"edit"_s);
        take.mode = RecentMode::DictateEdit;
        QCOMPARE(value(mapOf(itemOf(take)), "mark"), u"edit"_s);
    }

    void aRowNamesItsAppFromTheIdOrNotAtAll() {
        RecentFinished take = finished(u"done"_s, kNow, u"words"_s);
        take.appName.clear();
        take.appId = u"org.gnome.TextEditor"_s;
        QCOMPARE(lookOf(itemOf(take)).app, u"Text Editor"_s);
        take.appId.clear();
        QVERIFY(lookOf(itemOf(take)).app.isEmpty());
        QVERIFY(!value(mapOf(itemOf(take)), "accessibleName").startsWith(u','));
    }

    void aConversationRowQuotesTheAskAfterTheReply() {
        RecentConversation conversation = talk(u"c"_s, kNow, u"the\n\nreply"_s);
        conversation.ask = u"  the\nask "_s;
        QVariantMap row = mapOf(itemOf(conversation));
        QCOMPARE(value(row, "kind"), u"conversation"_s);
        QCOMPARE(value(row, "mark"), u"heyKivi"_s);
        QCOMPARE(value(row, "text"), u"the reply"_s);
        QCOMPARE(value(row, "ask"), u"\u201Cthe ask\u201D"_s);
        QCOMPARE(value(row, "copyText"), u"the\n\nreply"_s);
        conversation.kind = ConversationKind::Edit;
        QCOMPARE(value(mapOf(itemOf(conversation)), "mark"), u"edit"_s);
    }

    void theTitleReplacesOnlyAnAbsentAsk() {
        RecentConversation conversation = talk(u"c"_s, kNow, u"the reply"_s);
        conversation.title = u"a title"_s;
        QCOMPARE(value(mapOf(itemOf(conversation)), "ask"), u"\u201Ca title\u201D"_s);
        conversation.ask = u""_s;
        QVERIFY(value(mapOf(itemOf(conversation)), "ask").isEmpty());
        conversation.ask = u"  "_s;
        QVERIFY(value(mapOf(itemOf(conversation)), "ask").isEmpty());
    }

    void anAskThatRepeatsTheShownSentenceIsNotQuoted() {
        RecentConversation conversation = talk(u"c"_s, kNow, u"the reply"_s);
        conversation.ask = u"the  reply"_s;
        QVERIFY(value(mapOf(itemOf(conversation)), "ask").isEmpty());

        conversation.copyText = QString();
        conversation.statusText = u"Stopped"_s;
        conversation.ask = u"Stopped"_s;
        QVERIFY(value(mapOf(itemOf(conversation)), "ask").isEmpty());

        conversation.statusText = QString();
        conversation.ask = u"Kivi couldn\u2019t finish this one."_s;
        QVERIFY(value(mapOf(itemOf(conversation)), "ask").isEmpty());
    }

    void aConversationWithoutAReplyIsMuted() {
        RecentConversation conversation = talk(u"c"_s, kNow, {});
        conversation.copyText = QString();
        QVariantMap row = mapOf(itemOf(conversation));
        QVERIFY(row.value(u"muted"_s).toBool());
        QVERIFY(!row.value(u"copyable"_s).toBool());
        QCOMPARE(value(row, "text"), u"Kivi couldn\u2019t finish this one."_s);
        QVERIFY(value(row, "accessibleName").endsWith(u"Kivi couldn\u2019t finish this one."_s));

        conversation.statusText = u"You stopped it"_s;
        row = mapOf(itemOf(conversation));
        QVERIFY(row.value(u"muted"_s).toBool());
        QCOMPARE(value(row, "text"), u"You stopped it"_s);
    }

    void anEmptyReplyIsStillAReply() {
        RecentConversation conversation = talk(u"c"_s, kNow, u""_s);
        conversation.statusText = u"should not show"_s;
        const QVariantMap row = mapOf(itemOf(conversation));
        QVERIFY(!row.value(u"muted"_s).toBool());
        QVERIFY(row.value(u"copyable"_s).toBool());
        QVERIFY(value(row, "text").isEmpty());
        QVERIFY(value(row, "copyText").isEmpty());
    }

    void aLongReplyIsCutAtAWord() {
        const QString reply = u"word "_s.repeated(200);
        const QString text = value(mapOf(itemOf(talk(u"c"_s, kNow, reply))), "text");
        QCOMPARE(text, u"word "_s.repeated(143) + u"word\u2026"_s);
    }

    void anUnfinishedRowOffersRetryAndClear() {
        RecentUnfinished broken = failed(u"k"_s, localAt(QDate(2026, 3, 19), QTime(9, 5)), true);
        broken.captureId = u"cap"_s;
        broken.formattedText = u"  hello\n\nworld\t "_s;
        const QVariantMap row = mapOf(itemOf(broken));
        QCOMPARE(value(row, "kind"), u"unfinished"_s);
        QCOMPARE(value(row, "mark"), u"failed"_s);
        QCOMPARE(value(row, "captureId"), u"cap"_s);
        QCOMPARE(value(row, "title"), u"We couldn\u2019t finish this take."_s);
        QCOMPARE(value(row, "line"), u"hello world"_s);
        QCOMPARE(value(row, "copyText"), u"  hello\n\nworld\t "_s);
        QVERIFY(row.value(u"toRetry"_s).toBool());
        QCOMPARE(value(row, "time"), u"Yesterday"_s);
        QCOMPARE(value(row, "timeTip"), u"Yesterday, 9:05\u202FAM"_s);
        QVERIFY(row.value(u"showsRetry"_s).toBool());
        QVERIFY(row.value(u"showsClear"_s).toBool());
        QVERIFY(value(row, "badge").isEmpty());
        QCOMPARE(value(row, "accessibleName"),
                 u"We couldn\u2019t finish this take. hello world, Yesterday"_s);
    }

    void aTakeBeingRetriedShowsAChipAndNoButtons() {
        const RecentItem item = itemOf(failed(u"k"_s, kNow, true));
        const QVariantMap row = recentRowMap(lookOf(item, RetryStage::Waiting));
        QCOMPARE(value(row, "badge"), u"Waiting"_s);
        QCOMPARE(value(row, "title"), u"Waiting to retry this take"_s);
        QVERIFY(!row.value(u"showsRetry"_s).toBool());
        QVERIFY(!row.value(u"showsClear"_s).toBool());
    }

    void retryAllHidesEachRowsRetryButKeepsClear() {
        const RecentRowLook look = lookOf(itemOf(failed(u"k"_s, kNow, true)), RetryStage::None, true);
        QVERIFY(!look.showsRetry);
        QVERIFY(look.showsClear);
    }

    void savedWordsFallBackToTheRawOnes() {
        RecentUnfinished broken = failed(u"k"_s, kNow, true);
        broken.formattedText = u"   "_s;
        broken.rawText = u"raw"_s;
        QCOMPARE(value(mapOf(itemOf(broken)), "copyText"), u"raw"_s);
    }

    void aTakeThatCannotBeRetriedHasOnlyClear() {
        RecentUnfinished broken = failed(u"k"_s, kNow, false);
        broken.formattedText.clear();
        const QVariantMap row = mapOf(itemOf(broken));
        QVERIFY(!row.value(u"showsRetry"_s).toBool());
        QVERIFY(row.value(u"showsClear"_s).toBool());
        QVERIFY(!row.value(u"copyable"_s).toBool());
    }
};

QTEST_GUILESS_MAIN(RecentTests)
#include "ui_recent_tests.moc"
