// How one history take looks in the list.

#include "ui/models/historyrows.h"

#include <QDate>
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
    take.canRetry = false;
    take.hasRetainedAudio = false;
    take.incompleteAudio = false;
    return take;
}

} // namespace

class HistoryRowsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void muteWhenCopyTextIsMissing() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(take);
        QVERIFY(row.muted);
        QCOMPARE(row.rowText, u"Kivi couldn’t finish this one."_s);
        QCOMPARE(row.badge, HistoryBadge::HeyKivi);
    }

    void notMutedWhenCopyTextIsEmpty() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationCopyText = QString();
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(take);
        QVERIFY(!row.muted);
        QCOMPARE(row.rowText, QString());
    }

    void failedLineWhenNoAudioKept() {
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(failedTake());
        QCOMPARE(row.failedLine,
                 u"Kivi couldn’t finish this take, and no audio was kept to try again."_s);
        QVERIFY(!row.showsRetry);
        QCOMPARE(row.badge, HistoryBadge::Failed);
    }

    void voiceEditTitle() {
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::Edit), u"Voice edit"_s);
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::HeyKivi), u"Hey Kivi"_s);
        QCOMPARE(HistoryRows::kindTitle(HistoryKind::Dictation), u"Dictation"_s);

        HistoryTake edit = takeAt(kToday, 9, 5);
        edit.kind = HistoryKind::Edit;
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(edit);
        QCOMPARE(row.badge, HistoryBadge::Edit);
        QCOMPARE(row.badgeHelp, u"Slack · Voice edit"_s);
    }

    void dayTitleAndTimeLabel() {
        HistoryRows rows(kToday);
        QCOMPARE(rows.row(takeAt(kToday, 9, 5)).dayTitle, u"Today"_s);
        QCOMPARE(rows.row(takeAt(kToday.addDays(-1), 9, 5)).dayTitle, u"Yesterday"_s);
        QCOMPARE(rows.row(takeAt(kToday.addDays(-2), 9, 5)).dayTitle,
                 QLocale().dayName(kToday.addDays(-2).dayOfWeek(), QLocale::LongFormat));
        QCOMPARE(rows.row(takeAt(kToday.addDays(-8), 9, 5)).dayTitle, u"December 17"_s);
        QCOMPARE(rows.row(takeAt(QDate(2025, 12, 25), 9, 5)).dayTitle, u"December 25, 2025"_s);

        QCOMPARE(rows.row(takeAt(kToday, 9, 5)).timeLabel, u"9:05\u202fAM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 0, 0)).timeLabel, u"12:00\u202fAM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 12, 0)).timeLabel, u"12:00\u202fPM"_s);
        QCOMPARE(rows.row(takeAt(kToday, 23, 7)).timeLabel, u"11:07\u202fPM"_s);
    }

    void dayFirstLocalesPutTheDayFirst() {
        const QLocale previous = QLocale();
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        HistoryRows rows(kToday);
        const QString recent = rows.row(takeAt(kToday.addDays(-8), 9, 5)).dayTitle;
        const QString older = rows.row(takeAt(QDate(2025, 12, 25), 9, 5)).dayTitle;
        QLocale::setDefault(previous);
        QCOMPARE(recent, u"17 December"_s);
        QCOMPARE(older, u"25 December 2025"_s);
    }

    void rowTextKeepsTheFormattedWords() {
        HistoryRows rows(kToday);
        HistoryTake take = takeAt(kToday, 9, 5);
        QCOMPARE(rows.row(take).rowText, u"Hello formatted"_s);
        QCOMPARE(rows.row(take).appLabel, u"Slack"_s);
        QCOMPARE(rows.row(take).badge, HistoryBadge::None);
        QCOMPARE(rows.row(take).badgeHelp, u"Slack"_s);
        QVERIFY(rows.row(take).failedLine.isEmpty());

        take.formattedText = u"  a\n\n\n\nb  "_s;
        QCOMPARE(rows.row(take).rowText, u"a\n\nb"_s);

        take.formattedText.clear();
        take.rawText = u"only raw"_s;
        take.status = HistoryStatus::Done;
        QCOMPARE(rows.row(take).rowText, u"only raw"_s);

        take.appName.clear();
        QCOMPARE(rows.row(take).appLabel, u"Unknown app"_s);
    }

    void rowTextCutsALongTake() {
        HistoryRows rows(kToday);
        HistoryTake take = takeAt(kToday, 9, 5);
        take.formattedText = QString(6000, u'x');
        const QString cut = rows.row(take).rowText;
        QCOMPARE(cut.size(), 721);
        QVERIFY(cut.endsWith(u"…"_s));

        QString words;
        for (int i = 0; i < 200; ++i)
            words += u"word "_s;
        take.formattedText = words;
        const QString wordCut = rows.row(take).rowText;
        QVERIFY(wordCut.endsWith(u"…"_s));
        QVERIFY(wordCut.size() <= 721);
        QVERIFY(wordCut.size() >= 700);
    }

    void failedLineFollowsTheRetry() {
        HistoryRows rows(kToday);
        HistoryTake take = failedTake();
        QCOMPARE(rows.row(take, HistoryRetry::Running).failedLine, u"Retrying…"_s);
        QVERIFY(!rows.row(take, HistoryRetry::Running).showsRetry);

        QCOMPARE(rows.row(take, HistoryRetry::StillFailed).failedLine,
                 u"Still couldn’t finish. Check your internet, then try again."_s);

        take.canRetry = true;
        const HistoryRow retryable = rows.row(take);
        QCOMPARE(retryable.failedLine, u"Kivi couldn’t finish this take."_s);
        QVERIFY(retryable.showsRetry);

        take.canRetry = false;
        take.incompleteAudio = true;
        QCOMPARE(rows.row(take).failedLine,
                 u"Kivi couldn’t finish this take, and its audio is incomplete, so it can only be exported."_s);
    }

    void unfinishedRowShowsTheFailedBadge() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.status = HistoryStatus::Unfinished;
        take.formattedText = u"Partial"_s;
        take.canRetry = true;
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(take);
        QCOMPARE(row.badge, HistoryBadge::Failed);
        QCOMPARE(row.rowText, u"Partial"_s);
        QCOMPARE(row.failedLine, u"Kivi couldn’t finish this take."_s);
        QVERIFY(row.showsRetry);
        QCOMPARE(row.badgeHelp, u"Slack · Couldn’t finish"_s);
    }

    void blankTextLooksFailed() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.formattedText.clear();
        take.rawText = u"   "_s;
        take.status = HistoryStatus::Done;
        const HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.badge, HistoryBadge::Failed);
        QCOMPARE(row.failedLine, u"Kivi couldn’t finish this take, and no audio was kept to try again."_s);
    }

    void mutedLineUsesStatusText() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationStatusText = u"Declined"_s;
        HistoryRows rows(kToday);
        HistoryRow row = rows.row(take);
        QVERIFY(row.muted);
        QCOMPARE(row.rowText, u"Declined"_s);

        take.conversationStatusText = QString();
        row = rows.row(take);
        QVERIFY(row.muted);
        QCOMPARE(row.rowText, QString());

        take.conversationStatusText.reset();
        QCOMPARE(rows.row(take).rowText, u"Kivi couldn’t finish this one."_s);
    }

    void quotedAskOnTheListRow() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationCopyText = u"Here is the reply"_s;
        take.conversationAsk = u"What did I miss?"_s;
        HistoryRows rows(kToday);
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cWhat did I miss?\u201d"_s);

        take.conversationAsk = u"What\ndid I miss?"_s;
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cWhat did I miss?\u201d"_s);

        take.conversationAsk.clear();
        take.conversationTitle = u"The title"_s;
        QCOMPARE(rows.row(take).quotedAsk, u"\u201cThe title\u201d"_s);

        take.conversationAsk = u"Here   is the reply"_s;
        QCOMPARE(rows.row(take).quotedAsk, QString());
    }

    void whitespaceAskDoesNotUseTheTitle() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationCopyText = u"Here is the reply"_s;
        take.conversationAsk = u"   "_s;
        take.conversationTitle = u"The title"_s;
        QCOMPARE(HistoryRows(kToday).row(take).quotedAsk, QString());
    }

    void audioPendingFailsEvenWithText() {
        HistoryTake take = takeAt(kToday, 9, 0);
        take.capture = HistoryCapture::AudioPending;
        take.status = HistoryStatus::Done;
        take.formattedText = u"Still here"_s;
        const HistoryRow row = HistoryRows(kToday).row(take);
        QCOMPARE(row.rowText, u"Still here"_s);
        QCOMPARE(row.badge, HistoryBadge::Failed);
        QCOMPARE(row.failedLine, u"Kivi couldn’t finish this take, and no audio was kept to try again."_s);
    }

    void heyKiviRowUsesTheReply() {
        HistoryTake take = takeAt(kToday, 10, 0);
        take.kind = HistoryKind::HeyKivi;
        take.conversationCopyText = u"Here is the reply"_s;
        HistoryRows rows(kToday);
        const HistoryRow row = rows.row(take);
        QVERIFY(!row.muted);
        QCOMPARE(row.rowText, u"Here is the reply"_s);
        QCOMPARE(row.badge, HistoryBadge::HeyKivi);
        QCOMPARE(row.badgeHelp, u"Slack · Hey Kivi"_s);
        QVERIFY(row.failedLine.isEmpty());
    }
};

QTEST_GUILESS_MAIN(HistoryRowsTests)
#include "history_rows_tests.moc"
