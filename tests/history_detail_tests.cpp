#include "ui/models/historydetail.h"

#include <QDate>
#include <QLocale>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

using namespace kivi::ui;

namespace {

QDateTime atLocal(const QDate &day, int hour, int minute) {
    return QDateTime(day, QTime(hour, minute), QTimeZone(QTimeZone::LocalTime)).toUTC();
}

HistoryTake takeAt(int hour, int minute) {
    HistoryTake take;
    take.id = QStringLiteral("t1");
    take.appName = QStringLiteral("Slack");
    take.appKey = QStringLiteral("slack");
    take.createdAt = atLocal(QDate(2026, 12, 25), hour, minute);
    take.formattedText = QStringLiteral("Final text");
    take.rawText = QStringLiteral("Raw text");
    return take;
}

} // namespace

class HistoryDetailTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void failureTitleWhenRetryStillFailed() {
        const QDate today(2026, 12, 25);
        HistoryTake failed = takeAt(9, 5);
        failed.status = HistoryStatus::Failed;
        failed.canRetry = true;

        const HistoryPane first = HistoryDetail(failed, today).pane();
        QVERIFY(first.failed);
        QCOMPARE(first.failureTitle.english(), QStringLiteral("Kivi couldn’t finish this take"));

        const HistoryPane again = HistoryDetail(failed, today, false, true).pane();
        QCOMPARE(again.failureTitle.english(), QStringLiteral("Still couldn’t finish"));
        QCOMPARE(again.failureMessage.english(),
                 QStringLiteral("Kivi still can’t reach the server. Check your internet, then try again. "
                                "Your audio is safe on this PC."));

        HistoryTake open = takeAt(9, 5);
        open.status = HistoryStatus::Unfinished;
        const HistoryPane unfinished = HistoryDetail(open, today).pane();
        QVERIFY(unfinished.unfinished);
        QVERIFY(!unfinished.failed);
        QCOMPARE(unfinished.failureTitle.english(), QStringLiteral("Kivi couldn’t finish this take"));
        QVERIFY(unfinished.failureMessage.isEmpty());

        const HistoryPane finished = HistoryDetail(takeAt(9, 5), today).pane();
        QVERIFY(finished.failureTitle.isEmpty());
        QVERIFY(!finished.failed);
    }

    void downloadLabelWhenAudioKept() {
        const QDate today(2026, 12, 25);
        HistoryTake kept = takeAt(9, 5);
        kept.hasRetainedAudio = true;
        const HistoryPane audio = HistoryDetail(kept, today).pane();
        QVERIFY(audio.downloadAvailable);
        QCOMPARE(audio.downloadLabel.english(), QStringLiteral("Download audio"));
        QCOMPARE(audio.downloadDescription.english(), QStringLiteral("Save the kept recording as a WAV file"));

        kept.incompleteAudio = true;
        const HistoryPane incomplete = HistoryDetail(kept, today).pane();
        QCOMPARE(incomplete.downloadLabel.english(), QStringLiteral("Download incomplete audio"));
        QCOMPARE(incomplete.downloadDescription.english(),
                 QStringLiteral("Your audio is on this PC but is incomplete, so it can only be downloaded."));

        kept.hasRetainedAudio = false;
        kept.incompleteAudio = false;
        QVERIFY(!HistoryDetail(kept, today).pane().downloadAvailable);
    }

    void mutedOnlyWhenCopyMissing() {
        const QDate today(2026, 12, 25);
        HistoryTake hey = takeAt(10, 30);
        hey.kind = HistoryKind::HeyKivi;
        hey.conversationAsk = QStringLiteral("What happened?");

        const HistoryPane missing = HistoryDetail(hey, today).pane();
        QVERIFY(missing.conversation);
        QVERIFY(missing.muted);
        QVERIFY(missing.replyText.isEmpty());
        QCOMPARE(missing.outcomeText.english(), QStringLiteral("Kivi couldn’t finish this one."));
        QCOMPARE(missing.quotedAsk, QStringLiteral("“What happened?”"));
        QVERIFY(missing.originalNote.isEmpty());
        QVERIFY(!missing.downloadAvailable);
        QVERIFY(!missing.retried);

        hey.conversationCopyText = QString();
        const HistoryPane emptyCopy = HistoryDetail(hey, today).pane();
        QVERIFY(!emptyCopy.muted);
        QVERIFY(emptyCopy.displayText.isEmpty());
        QVERIFY(emptyCopy.outcomeText.isEmpty());

        hey.conversationCopyText = QStringLiteral("The reply text");
        const HistoryPane present = HistoryDetail(hey, today).pane();
        QVERIFY(!present.muted);
        QCOMPARE(present.replyText, QStringLiteral("The reply text"));
        QCOMPARE(present.copyText, QStringLiteral("The reply text"));
        QCOMPARE(present.quotedAsk, QStringLiteral("“What happened?”"));

        hey.conversationAsk = QStringLiteral("The reply text");
        QVERIFY(HistoryDetail(hey, today).pane().quotedAsk.isEmpty());

        hey.conversationAsk.clear();
        hey.conversationTitle = QStringLiteral("Weekly summary");
        QCOMPARE(HistoryDetail(hey, today).pane().quotedAsk, QStringLiteral("“Weekly summary”"));

        HistoryTake spoken = takeAt(10, 30);
        QVERIFY(!HistoryDetail(spoken, today).pane().muted);
        hey.retried = true;
        QVERIFY(!HistoryDetail(hey, today).pane().retried);
    }

    void textSizeShrinksForLongText() {
        const QDate today(2026, 12, 25);
        HistoryTake take = takeAt(9, 5);
        take.formattedText = QString(140, QLatin1Char('a'));
        HistoryPane view = HistoryDetail(take, today).pane();
        QCOMPARE(view.textSize, 23.0);
        QCOMPARE(view.textLineHeight, 32.0);

        take.formattedText = QString(141, QLatin1Char('a'));
        view = HistoryDetail(take, today).pane();
        QCOMPARE(view.textSize, 20.0);
        QCOMPARE(view.textLineHeight, 29.0);

        take.formattedText = QString(420, QLatin1Char('a'));
        QCOMPARE(HistoryDetail(take, today).pane().textSize, 20.0);

        take.formattedText = QString(421, QLatin1Char('a'));
        view = HistoryDetail(take, today).pane();
        QCOMPARE(view.textSize, 18.0);
        QCOMPARE(view.textLineHeight, 28.0);

        HistoryTake hey = takeAt(9, 5);
        hey.kind = HistoryKind::HeyKivi;
        hey.conversationCopyText = QString(500, QLatin1Char('a'));
        view = HistoryDetail(hey, today).pane();
        QCOMPARE(view.textSize, 20.0);
        QCOMPARE(view.textLineHeight, 29.0);
    }

    void originalNoteWhenTextIsUnchanged() {
        const QDate today(2026, 12, 25);
        HistoryTake take = takeAt(9, 5);
        HistoryPane changed = HistoryDetail(take, today).pane();
        QVERIFY(changed.hasOriginal);
        QVERIFY(changed.originalNote.isEmpty());
        QCOMPARE(changed.displayText, QStringLiteral("Final text"));
        QCOMPARE(HistoryDetail(take, today, true).pane().displayText, QStringLiteral("Raw text"));
        QCOMPARE(HistoryDetail(take, today, true).pane().copyText, QStringLiteral("Raw text"));

        take.rawText = take.formattedText;
        HistoryPane same = HistoryDetail(take, today, true).pane();
        QVERIFY(!same.hasOriginal);
        QCOMPARE(same.originalNote.english(), QStringLiteral("No changes"));
        QCOMPARE(same.displayText, QStringLiteral("Final text"));

        take.rawText.clear();
        const HistoryPane missing = HistoryDetail(take, today).pane();
        QVERIFY(!missing.hasOriginal);
        QCOMPARE(missing.originalNote.english(), QStringLiteral("Original not saved"));
    }

    void metadataLineNamesToday() {
        const QDate today(2026, 12, 25);
        QCOMPARE(HistoryDetail(takeAt(9, 5), today).pane().metadataLine, QStringLiteral("Today, 9:05\u202fAM"));
        QCOMPARE(HistoryDetail(takeAt(0, 0), today).pane().metadataLine, QStringLiteral("Today, 12:00\u202fAM"));
        QCOMPARE(HistoryDetail(takeAt(12, 0), today).pane().metadataLine, QStringLiteral("Today, 12:00\u202fPM"));
        QCOMPARE(HistoryDetail(takeAt(23, 7), today).pane().metadataLine, QStringLiteral("Today, 11:07\u202fPM"));

        HistoryTake yesterday = takeAt(9, 5);
        yesterday.createdAt = atLocal(today.addDays(-1), 9, 5);
        QCOMPARE(HistoryDetail(yesterday, today).pane().metadataLine, QStringLiteral("Yesterday, 9:05\u202fAM"));

        HistoryTake weekday = takeAt(9, 5);
        weekday.createdAt = atLocal(today.addDays(-2), 9, 5);
        QCOMPARE(HistoryDetail(weekday, today).pane().metadataLine, QStringLiteral("Wednesday, 9:05\u202fAM"));

        HistoryTake older = takeAt(9, 5);
        older.createdAt = atLocal(today.addDays(-8), 9, 5);
        QCOMPARE(HistoryDetail(older, today).pane().metadataLine, QStringLiteral("December 17, 9:05\u202fAM"));

        HistoryTake lastYear = takeAt(9, 5);
        lastYear.createdAt = atLocal(QDate(2025, 12, 25), 9, 5);
        QCOMPARE(HistoryDetail(lastYear, today).pane().metadataLine,
                 QStringLiteral("December 25, 2025, 9:05\u202fAM"));

        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        QCOMPARE(HistoryDetail(older, today).pane().metadataLine, QStringLiteral("17 December, 9:05\u202fAM"));
        QCOMPARE(HistoryDetail(lastYear, today).pane().metadataLine,
                 QStringLiteral("25 December 2025, 9:05\u202fAM"));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void failureMessageNamesWhatToDoNext() {
        const QDate today(2026, 12, 25);
        HistoryTake failed = takeAt(9, 5);
        failed.status = HistoryStatus::Failed;
        failed.formattedText.clear();
        failed.rawText.clear();
        failed.canRetry = true;
        QCOMPARE(HistoryDetail(failed, today).pane().failureMessage.english(),
                 QStringLiteral("The network dropped before Kivi finished. Your audio is saved on this PC, "
                                "so you can try again."));

        failed.canRetry = false;
        QCOMPARE(HistoryDetail(failed, today).pane().failureMessage.english(),
                 QStringLiteral("The connection dropped before any audio reached Kivi, so there is nothing to "
                                "try again with."));

        failed.incompleteAudio = true;
        QCOMPARE(HistoryDetail(failed, today).pane().failureMessage.english(),
                 QStringLiteral("Your audio is on this PC but is incomplete, so it can only be downloaded."));

        HistoryTake silent = takeAt(9, 5);
        silent.formattedText.clear();
        silent.rawText.clear();
        silent.capture = HistoryCapture::Complete;
        QCOMPARE(HistoryDetail(silent, today).pane().failureMessage.english(),
                 QStringLiteral("No words came through in this take, and no audio was kept to try again."));
    }

    void suspectUsesTheNoWordsSentence() {
        const QDate today(2026, 12, 25);
        const QString noWords = QStringLiteral(
            "No words came through in this take, and no audio was kept to try again.");
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Unfinished;
        take.formattedText.clear();
        take.rawText.clear();
        take.capture = HistoryCapture::Suspect;
        QCOMPARE(HistoryDetail(take, today).pane().failureTitle.english(),
                 QStringLiteral("Kivi couldn’t finish this take"));
        QCOMPARE(HistoryDetail(take, today).pane().failureMessage.english(), noWords);

        take.capture = HistoryCapture::Complete;
        take.status = HistoryStatus::Done;
        QCOMPARE(HistoryDetail(take, today).pane().failureMessage.english(), noWords);

        take.capture = HistoryCapture::Retried;
        QCOMPARE(HistoryDetail(take, today).pane().failureMessage.english(), noWords);
    }

    void unknownUsesTheDroppedConnectionSentence() {
        const QDate today(2026, 12, 25);
        const QString dropped = QStringLiteral(
            "The connection dropped before any audio reached Kivi, so there is nothing to try again with.");
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Unfinished;
        take.formattedText.clear();
        take.rawText.clear();
        take.capture = HistoryCapture::Unknown;
        QCOMPARE(HistoryDetail(take, today).pane().failureMessage.english(), dropped);

        take.capture = HistoryCapture::AudioPending;
        QCOMPARE(HistoryDetail(take, today).pane().failureMessage.english(), dropped);
    }
};

QTEST_GUILESS_MAIN(HistoryDetailTests)
#include "history_detail_tests.moc"
