#include "ui/models/dates.h"
#include "ui/models/historyrows.h"

#include <QLocale>
#include <QTimeZone>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace kivi::ui;

namespace {

const QDate kToday(2026, 12, 25);

HistoryTake takeAt(const QDate &day, int hour, int minute) {
    HistoryTake take;
    take.id = u"t1"_s;
    take.appName = u"Slack"_s;
    take.appKey = u"slack"_s;
    take.createdAt = QDateTime(day, QTime(hour, minute), QTimeZone::LocalTime);
    take.formattedText = u"Hello formatted"_s;
    take.rawText = u"hello raw"_s;
    return take;
}

HistoryTake failedTake() {
    HistoryTake take = takeAt(kToday, 9, 0);
    take.formattedText.clear();
    take.rawText.clear();
    take.status = HistoryStatus::Failed;
    return take;
}

bool patternMonthFirst(const QLocale &locale) {
    const QString pattern = locale.dateFormat(QLocale::LongFormat);
    int month = -1;
    int day = -1;
    bool quoted = false;
    for (int i = 0; i < pattern.size(); ++i) {
        if (pattern.at(i) == u'\'') {
            if (i + 1 < pattern.size() && pattern.at(i + 1) == u'\'') {
                ++i;
                continue;
            }
            quoted = !quoted;
            continue;
        }
        if (quoted)
            continue;
        if (pattern.at(i) == u'M' && month < 0)
            month = i;
        if (pattern.at(i) == u'd' && day < 0) {
            int run = 1;
            while (i + run < pattern.size() && pattern.at(i + run) == u'd')
                ++run;
            if (run <= 2)
                day = i;
            i += run - 1;
        }
    }
    return month >= 0 && day >= 0 && month < day;
}

} // namespace

class HistoryRowsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void kindTitlesAndBadgeHelp() {
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::Edit).english(), u"Voice edit"_s);
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::HeyKivi).english(), u"Hey Kivi"_s);
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::Dictation).english(), u"Dictation"_s);
        HistoryTake edit = takeAt(kToday, 9, 5);
        edit.kind = HistoryKind::Edit;
        const HistoryRow row = HistoryRows(kToday).row(edit);
        QCOMPARE(row.badge, HistoryBadge::Edit);
        QCOMPARE(row.badgeHelp.english(), u"Slack \u00b7 Voice edit"_s);
        QCOMPARE(historyRowMap(row).value(u"badgeHelp"_s).toString(), row.badgeHelp.english());
    }

    void dayTitleAndClockFollowTheLongDate() {
        HistoryRows rows(kToday);
        QCOMPARE(rows.row(takeAt(kToday, 9, 5)).dayTitle, u"Today"_s);
        QCOMPARE(rows.row(takeAt(kToday.addDays(-1), 9, 5)).dayTitle, u"Yesterday"_s);
        QCOMPARE(rows.row(takeAt(kToday.addDays(-2), 9, 5)).dayTitle, u"Wednesday"_s);
        QCOMPARE(rows.row(takeAt(kToday.addDays(-8), 9, 5)).dayTitle, u"December 17"_s);
        QCOMPARE(rows.row(takeAt(QDate(2025, 12, 25), 9, 5)).dayTitle, u"December 25, 2025"_s);
        QCOMPARE(rows.row(takeAt(kToday, 9, 5)).timeLabel, u"9:05\u202fAM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 0, 0)).timeLabel, u"12:00\u202fAM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 12, 0)).timeLabel, u"12:00\u202fPM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 23, 7)).timeLabel, u"11:07\u202fPM"_s);

        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        QCOMPARE(rows.row(takeAt(kToday.addDays(-8), 9, 5)).dayTitle, u"17 December"_s);
        QCOMPARE(rows.row(takeAt(QDate(2025, 12, 25), 9, 5)).dayTitle, u"25 December 2025"_s);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void monthFirstFollowsTheLongPattern() {
        const QList<QLocale> locales{QLocale(QLocale::English, QLocale::UnitedStates),
                                     QLocale(QLocale::English, QLocale::Canada),
                                     QLocale(QLocale::English, QLocale::UnitedKingdom),
                                     QLocale(QLocale::English, QLocale::India),
                                     QLocale(QLocale::Danish, QLocale::Denmark),
                                     QLocale(QLocale::Swedish, QLocale::Sweden)};
        for (const QLocale &locale : locales)
            QCOMPARE(monthFirst(locale), patternMonthFirst(locale));
        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), kToday), u"Dec 3 \u2013 7"_s);
        QCOMPARE(rangeTitle(QDate(2025, 12, 3), QDate(2025, 12, 7), kToday), u"Dec 3, 2025 \u2013 Dec 7, 2025"_s);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        const QString month = QLocale().monthName(12, QLocale::ShortFormat);
        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), kToday), u"3 \u2013 7 %1"_s.arg(month));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void rowTextClipsAndNamesAnUnknownApp() {
        HistoryRows rows(kToday);
        HistoryTake take = takeAt(kToday, 9, 5);
        QCOMPARE(rows.row(take).rowText, u"Hello formatted"_s);
        QCOMPARE(rows.row(take).badge, HistoryBadge::None);
        QCOMPARE(rows.row(take).badgeHelp.english(), u"Slack"_s);
        QVERIFY(rows.row(take).failedLine.isEmpty());
        take.formattedText = u"  a\n\n\n\nb  "_s;
        QCOMPARE(rows.row(take).rowText, u"a\n\nb"_s);
        take.formattedText.clear();
        take.rawText = u"only raw"_s;
        QCOMPARE(rows.row(take).rowText, u"only raw"_s);
        take.appName.clear();
        take.appKey.clear();
        QCOMPARE(rows.row(take).appLabel, u"kivi"_s);

        take = takeAt(kToday, 9, 5);
        take.formattedText = QString(6000, u'x');
        QCOMPARE(rows.row(take).rowText.size(), 721);
        QVERIFY(rows.row(take).rowText.endsWith(u"\u2026"_s));
    }

    void failedLineComesFromRetryCopy() {
        HistoryRows rows(kToday);
        HistoryTake take = failedTake();
        QCOMPARE(rows.row(take).failedLine.english(),
                 u"Kivi couldn\u2019t finish this take, and no audio was kept to try again."_s);
        QVERIFY(!rows.row(take).showsRetry);
        QCOMPARE(rows.row(take, RetryStage::Retrying).failedLine.english(), u"Retrying\u2026"_s);
        QVERIFY(!rows.row(take, RetryStage::Retrying).showsRetry);
        QCOMPARE(rows.row(take, RetryStage::None, true).failedLine.english(),
                 u"Still couldn\u2019t finish. Check your internet, then try again."_s);
        take.canRetry = true;
        QVERIFY(rows.row(take).showsRetry);
        QCOMPARE(rows.row(take).failedLine.english(), u"Kivi couldn\u2019t finish this take."_s);
        take.canRetry = false;
        take.incompleteAudio = true;
        QCOMPARE(rows.row(take).failedLine.english(),
                 u"Kivi couldn\u2019t finish this take, and its audio is incomplete, so it can only be exported."_s);
    }

    void aFailedTakeWithTextStaysFailed() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.status = HistoryStatus::Failed;
        const HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.badge, HistoryBadge::Failed);
        QCOMPARE(row.rowText, u"Hello formatted"_s);
        QVERIFY(!row.failedLine.isEmpty());

        take.status = HistoryStatus::Done;
        take.capture = HistoryCapture::AudioPending;
        QCOMPARE(HistoryRows(kToday).row(take).badge, HistoryBadge::Failed);
    }

    void unfinishedAndBlankTakesUseTheFailedBadge() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.status = HistoryStatus::Unfinished;
        take.formattedText = u"Partial"_s;
        take.canRetry = true;
        const HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.badge, HistoryBadge::Failed);
        QCOMPARE(row.failedLine.english(), u"Kivi couldn\u2019t finish this take."_s);
        QVERIFY(row.showsRetry);
        QCOMPARE(row.badgeHelp.english(), u"Slack \u00b7 Couldn\u2019t finish"_s);

        take.formattedText.clear();
        take.rawText = u"   "_s;
        take.status = HistoryStatus::Done;
        take.canRetry = false;
        QCOMPARE(HistoryRows(kToday).row(take).badge, HistoryBadge::Failed);
    }

    void retryCopyAndRecordTimes() {
        RetryFacts facts;
        facts.canRetry = true;
        const RetryRowText waiting = RetryCopy::recordRow(facts, RetryStage::Waiting);
        QCOMPARE(waiting.title.english(), u"Waiting to retry this take"_s);
        QCOMPARE(RetryCopy::chip(RetryStage::None).isEmpty(), true);
        QCOMPARE(RetryCopy::chip(RetryStage::Retrying).english(), u"Retrying"_s);
        QCOMPARE(RetryCopy::moreTitle(1234567).english(), u"12,34,567 more in History"_s);
        QCOMPARE(RetryCopy::summaryTitle(1).english(), u"1 take to retry"_s);
        QCOMPARE(RetryCopy::retryAllProgress(0, 3).english(), u"Retrying 1 of 3"_s);
        QCOMPARE(RetryCopy::toggleTitle(true, 4).english(), u"Hide"_s);
        QCOMPARE(RetryCopy::toggleTitle(false, 1).english(), u"View"_s);

        const QDateTime now(kToday, QTime(9, 5), QTimeZone::LocalTime);
        QCOMPARE(recordRowTimeTip(now, now), QString());
        QCOMPARE(recordRowTime(QDateTime(kToday.addDays(2), QTime(9, 5), QTimeZone::LocalTime), now), u"27 Dec"_s);
        QCOMPARE(recordDay(kToday.addDays(-8), kToday), u"17 December"_s);
    }

    void heyKiviUsesTheReplyAndDoesNotFallThroughABlankAsk() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        HistoryRows rows(kToday);
        QVERIFY(rows.row(take).muted);
        QCOMPARE(rows.row(take).rowText, u"Kivi couldn\u2019t finish this one."_s);
        QCOMPARE(rows.row(take).badge, HistoryBadge::HeyKivi);

        take.conversationCopyText = QString();
        QVERIFY(!rows.row(take).muted);
        QCOMPARE(rows.row(take).rowText, QString());

        take.conversationCopyText = u"Here is the reply"_s;
        take.conversationAsk = u"What did I miss?"_s;
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cWhat did I miss?\u201d"_s);
        take.conversationAsk = u"What\ndid I miss?"_s;
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cWhat did I miss?\u201d"_s);
        take.conversationAsk = u"Here   is the reply"_s;
        QCOMPARE(rows.row(take).quotedAsk, QString());
        take.conversationAsk = u"   "_s;
        take.conversationTitle = u"The title"_s;
        QCOMPARE(rows.row(take).quotedAsk, QString());
        take.conversationAsk.clear();
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cThe title\u201d"_s);
        take.conversationAsk = u""_s;
        QCOMPARE(rows.row(take).quotedAsk, QString());

        take.status = HistoryStatus::Failed;
        QCOMPARE(rows.row(take).badge, HistoryBadge::HeyKivi);
    }

    void defectUnnamedAppShowsItsId() {
        HistoryTake take = takeAt(kToday, 9, 5);
        take.appName.clear();
        take.appKey = u"org.gnome.TextEditor"_s;
        QCOMPARE(HistoryRows(kToday).row(take).appLabel, u"Text Editor"_s);
    }
    void defectRetryingRowSaysRetrying() {
        HistoryTake take = failedTake();
        QCOMPARE(HistoryRows(kToday).row(take, RetryStage::Waiting).failedLine.english(), u"Retrying\u2026"_s);
    }
    void defectDoneTakeHasNoFailureLine() {
        QVERIFY(HistoryRows(kToday).row(takeAt(kToday, 9, 0), RetryStage::None, true).failedLine.isEmpty());
    }

    void aLongRowIsCutBetweenWords() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.formattedText = u"word "_s.repeated(200);
        const QString text = HistoryRows(kToday).row(take).rowText;
        QVERIFY(text.endsWith(u"word\u2026"_s));
        QVERIFY(text.size() > 700 && text.size() <= 721);
    }

    void copyIsOfferedForWordsAndTheirOriginal() {
        HistoryTake take = takeAt(kToday, 9, 0);
        HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.copyText, u"Hello formatted"_s);
        QCOMPARE(row.originalText, u"hello raw"_s);
        QCOMPARE(row.letterText, u"S"_s);
        take.rawText = take.formattedText;
        QVERIFY(HistoryRows(kToday).row(take).originalText.isEmpty());

        take.status = HistoryStatus::Failed;
        take.rawText = u"hello raw"_s;
        row = HistoryRows(kToday).row(take);
        QVERIFY(row.copyText.isEmpty());
        QVERIFY(row.originalText.isEmpty());

        take.status = HistoryStatus::Unfinished;
        QCOMPARE(HistoryRows(kToday).row(take).copyText, u"Hello formatted"_s);
    }

    void aConversationWithoutAReplyShowsTheServersStatus() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationStatusText = u"Declined"_s;
        const HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.rowText, u"Declined"_s);
        QVERIFY(row.muted);
        QVERIFY(row.copyText.isEmpty());

        take.conversationCopyText = u"Here is the reply"_s;
        QCOMPARE(HistoryRows(kToday).row(take).rowText, u"Here is the reply"_s);
        QCOMPARE(HistoryRows(kToday).row(take).copyText, u"Here is the reply"_s);
    }

    void searchWordsAreMarkedInTheRow() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.formattedText = u"Caf\u00e9 report"_s;
        const HistoryRow row = HistoryRows(kToday, HistorySearch(u"cafe report"_s)).row(take);
        QCOMPARE(row.marks.size(), 2);
        QCOMPARE(row.marks.at(0).start, 0);
        QCOMPARE(row.marks.at(0).length, 4);
        QCOMPARE(row.marks.at(1).start, 5);
        QCOMPARE(row.marks.at(1).length, 6);
        QCOMPARE(historyRowMap(row).value(u"marks"_s).toList().size(), 2);
    }

    void theSpokenNameOfARowCarriesAppTimeRetryAndWords() {
        HistoryTake take = takeAt(kToday, 9, 5);
        take.retried = true;
        take.formattedText = u"first line\nsecond"_s;
        QCOMPARE(HistoryRows(kToday).row(take).accessibleName, u"Slack, 9:05\u202fAM, retried, first line"_s);
    }

    void theListNamesItsPagerAndDeletes() {
        QCOMPARE(HistoryRows::pagerTitle(false).english(), u"Show more"_s);
        QCOMPARE(HistoryRows::pagerTitle(true).english(), u"Show newer"_s);
        QCOMPARE(HistoryRows::pageError().english(), u"Couldn\u2019t load more takes."_s);
        QCOMPARE(HistoryRows::copyError().english(), u"Couldn\u2019t copy. Try again."_s);
        QCOMPARE(HistoryRows::deleteNotice(false).english(), u"Take deleted"_s);
        QCOMPARE(HistoryRows::deleteNotice(true).english(), u"Conversation deleted"_s);
        QCOMPARE(HistoryRows::deleteError(false).english(), u"Couldn\u2019t delete this take. Try again."_s);
        QCOMPARE(HistoryRows::deleteError(true).english(), u"Couldn\u2019t delete this conversation. Try again."_s);
    }
};

QTEST_GUILESS_MAIN(HistoryRowsTests)
#include "history_rows_tests.moc"
