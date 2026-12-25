#include "ui/models/historydetail.h"
#include "ui/models/text.h"

#include <QLocale>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

using namespace kivi::ui;
using namespace Qt::StringLiterals;

namespace {

const QDate kToday(2026, 12, 25);

QDateTime atLocal(const QDate &day, int hour, int minute) {
    return QDateTime(day, QTime(hour, minute), QTimeZone(QTimeZone::LocalTime));
}

HistoryTake takeAt(int hour, int minute) {
    HistoryTake take;
    take.id = u"t1"_s;
    take.appName = u"Slack"_s;
    take.createdAt = atLocal(kToday, hour, minute);
    take.formattedText = u"Final text"_s;
    take.rawText = u"Raw text"_s;
    return take;
}

} // namespace

class HistoryDetailTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void failureCardForAFailedAndAnUnfinishedTake() {
        HistoryTake failed = takeAt(9, 5);
        failed.status = HistoryStatus::Failed;
        failed.canRetry = true;
        failed.formattedText.clear();
        failed.rawText.clear();
        const HistoryPane first = HistoryDetail(failed, kToday).pane();
        QCOMPARE(first.state, HistoryPaneState::Failed);
        QCOMPARE(first.failureTitle.english(), u"Kivi couldn\u2019t finish this take"_s);
        QCOMPARE(first.failureMessage.english(),
                 u"The network dropped before Kivi finished. Your audio is saved on this PC, so you can try again."_s);

        const HistoryPane again = HistoryDetail(failed, kToday, false, RetryStage::None, true).pane();
        QCOMPARE(again.failureTitle.english(), u"Still couldn\u2019t finish"_s);
        QCOMPARE(again.failureMessage.english(),
                 u"Kivi still can\u2019t reach the server. Check your internet, then try again. "
                 "Your audio is safe on this PC."_s);

        HistoryTake open = takeAt(9, 5);
        open.status = HistoryStatus::Unfinished;
        open.canRetry = true;
        const HistoryPane unfinished = HistoryDetail(open, kToday).pane();
        QCOMPARE(unfinished.state, HistoryPaneState::Unfinished);
        QCOMPARE(unfinished.failureTitle.english(), u"Kivi couldn\u2019t finish this take"_s);
        QVERIFY(unfinished.failureMessage.isEmpty());
        QVERIFY(HistoryDetail(takeAt(9, 5), kToday).pane().failureTitle.isEmpty());
    }

    void aFailedTakeWithTextIsFailedInTheDetailToo() {
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Failed;
        const HistoryPane pane = HistoryDetail(take, kToday, false, RetryStage::None, true).pane();
        QCOMPARE(pane.state, HistoryPaneState::Failed);
        QVERIFY(!pane.hasText);
        QCOMPARE(pane.displayText, u"Final text"_s);
        QCOMPARE(pane.failureTitle.english(), u"Still couldn\u2019t finish"_s);
        QVERIFY(!pane.failureMessage.isEmpty());

        take.capture = HistoryCapture::AudioPending;
        take.status = HistoryStatus::Done;
        QCOMPARE(HistoryDetail(take, kToday).pane().state, HistoryPaneState::Failed);
        QVERIFY(!HistoryDetail(take, kToday).pane().hasText);
    }

    void failureMessageNamesWhatToDoNext() {
        HistoryTake failed = takeAt(9, 5);
        failed.status = HistoryStatus::Failed;
        failed.formattedText.clear();
        failed.rawText.clear();
        failed.canRetry = false;
        QCOMPARE(HistoryDetail(failed, kToday).pane().failureMessage.english(),
                 u"The connection dropped before any audio reached Kivi, so there is nothing to try again with."_s);
        failed.incompleteAudio = true;
        QCOMPARE(HistoryDetail(failed, kToday).pane().failureMessage.english(),
                 u"Your audio is on this PC but is incomplete, so it can only be downloaded."_s);

        HistoryTake silent = takeAt(9, 5);
        silent.formattedText.clear();
        silent.rawText.clear();
        silent.capture = HistoryCapture::Complete;
        const QString noWords = u"No words came through in this take, and no audio was kept to try again."_s;
        QCOMPARE(HistoryDetail(silent, kToday).pane().failureMessage.english(), noWords);
        silent.capture = HistoryCapture::Suspect;
        silent.status = HistoryStatus::Unfinished;
        QCOMPARE(HistoryDetail(silent, kToday).pane().failureMessage.english(), noWords);
        silent.capture = HistoryCapture::Retried;
        silent.status = HistoryStatus::Done;
        QCOMPARE(HistoryDetail(silent, kToday).pane().failureMessage.english(), noWords);
        silent.capture = HistoryCapture::Unknown;
        QCOMPARE(HistoryDetail(silent, kToday).pane().failureMessage.english(),
                 u"The connection dropped before any audio reached Kivi, so there is nothing to try again with."_s);
    }

    void downloadAndOriginalNotes() {
        HistoryTake kept = takeAt(9, 5);
        kept.hasRetainedAudio = true;
        const HistoryPane audio = HistoryDetail(kept, kToday).pane();
        QVERIFY(audio.downloadAvailable);
        QCOMPARE(audio.downloadLabel.english(), u"Download audio"_s);
        QCOMPARE(audio.downloadDescription.english(), u"Save the kept recording as a WAV file"_s);
        kept.incompleteAudio = true;
        QCOMPARE(HistoryDetail(kept, kToday).pane().downloadLabel.english(), u"Download incomplete audio"_s);
        QCOMPARE(HistoryDetail(kept, kToday).pane().downloadDescription.english(),
                 u"incomplete recording \u00b7 some audio is missing"_s);
        kept.audioIncomplete = true;
        QCOMPARE(HistoryDetail(kept, kToday).pane().downloadDescription.english(),
                 u"incomplete recording \u00b7 only the saved beginning is available"_s);
        kept.partialRecording = true;
        QCOMPARE(HistoryDetail(kept, kToday).pane().downloadDescription.english(),
                 u"partial recording \u00b7 kivi closed before it finished \u2014 retry sends what was saved"_s);
        kept.hasRetainedAudio = false;
        QVERIFY(!HistoryDetail(kept, kToday).pane().downloadAvailable);

        HistoryTake take = takeAt(9, 5);
        QVERIFY(HistoryDetail(take, kToday).pane().hasOriginal);
        QCOMPARE(HistoryDetail(take, kToday, true).pane().displayText, u"Raw text"_s);
        take.rawText = take.formattedText;
        QCOMPARE(HistoryDetail(take, kToday).pane().originalNote.english(), u"No changes"_s);
        take.rawText.clear();
        QCOMPARE(HistoryDetail(take, kToday).pane().originalNote.english(), u"Original not saved"_s);
    }

    void textSizeAndTheWhenLine() {
        HistoryTake take = takeAt(9, 5);
        take.formattedText = QString(140, u'a');
        QCOMPARE(HistoryDetail(take, kToday).pane().textSize, 23.0);
        take.formattedText = QString(141, u'a');
        QCOMPARE(HistoryDetail(take, kToday).pane().textSize, 20.0);
        take.formattedText = QString(421, u'a');
        HistoryPane view = HistoryDetail(take, kToday).pane();
        QCOMPARE(view.textSize, 18.0);
        QCOMPARE(view.textLineHeight, 28.0);

        QCOMPARE(HistoryDetail(takeAt(9, 5), kToday).pane().when, u"Today, 9:05\u202fAM"_s);
        QCOMPARE(HistoryDetail(takeAt(0, 0), kToday).pane().when, u"Today, 12:00\u202fAM"_s);
        QCOMPARE(HistoryDetail(takeAt(12, 0), kToday).pane().when, u"Today, 12:00\u202fPM"_s);
        QCOMPARE(HistoryDetail(takeAt(23, 7), kToday).pane().when, u"Today, 11:07\u202fPM"_s);
        HistoryTake older = takeAt(9, 5);
        older.createdAt = atLocal(kToday.addDays(-8), 9, 5);
        QCOMPARE(HistoryDetail(older, kToday).pane().when, u"December 17, 9:05\u202fAM"_s);
        QCOMPARE(HistoryDetail(takeAt(9, 5), kToday).pane().letterText, u"S"_s);

        HistoryTake unnamed = takeAt(9, 5);
        unnamed.appName.clear();
        QCOMPARE(HistoryDetail(unnamed, kToday).pane().appLabel, u"kivi"_s);
        QCOMPARE(historyPaneMap(HistoryDetail(unnamed, kToday).pane()).value(u"appLabel"_s).toString(), u"kivi"_s);
    }

    void conversationAndRetryStatus() {
        HistoryTake hey = takeAt(10, 30);
        hey.kind = HistoryKind::HeyKivi;
        hey.conversationAsk = u"What happened?"_s;
        const HistoryPane missing = HistoryDetail(hey, kToday).pane();
        QVERIFY(missing.muted);
        QCOMPARE(missing.outcomeText.english(), u"Kivi couldn\u2019t finish this one."_s);
        QCOMPARE(missing.quotedAsk, u"\u201cWhat happened?\u201d"_s);
        QVERIFY(!missing.downloadAvailable);
        hey.retried = true;
        QVERIFY(!HistoryDetail(hey, kToday).pane().retried);
        hey.conversationCopyText = u"The reply text"_s;
        QVERIFY(!HistoryDetail(hey, kToday).pane().muted);
        QCOMPARE(HistoryDetail(hey, kToday).pane().textSize, 20.0);
        hey.conversationAsk = u"   "_s;
        hey.conversationTitle = u"Weekly summary"_s;
        QVERIFY(HistoryDetail(hey, kToday).pane().quotedAsk.isEmpty());

        HistoryTake spoken = takeAt(9, 5);
        spoken.retried = true;
        QVERIFY(HistoryDetail(spoken, kToday).pane().retried);
        const HistoryPane retrying = HistoryDetail(spoken, kToday, false, RetryStage::Retrying).pane();
        QCOMPARE(retrying.retryProgress.english(), u"Retrying \u00b7 sending your recording\u2026"_s);
        QVERIFY(retrying.failureTitle.isEmpty());
    }

    void defectUnnamedAppShowsItsId() {
        HistoryTake take = takeAt(9, 5);
        take.appName.clear();
        take.appKey = u"org.gnome.TextEditor"_s;
        QCOMPARE(HistoryDetail(take, kToday).pane().appLabel, u"Text Editor"_s);
    }
    void defectBlankFormattedTextShowsTheRawWords() {
        HistoryTake take = takeAt(9, 5);
        take.formattedText.clear();
        const HistoryPane pane = HistoryDetail(take, kToday).pane();
        QCOMPARE(pane.displayText, u"Raw text"_s);
        QVERIFY(!pane.hasOriginal);
    }
    void defectEditTakeHasNoSheetDownload() {
        HistoryTake take = takeAt(9, 5);
        take.kind = HistoryKind::Edit;
        take.hasRetainedAudio = true;
        QVERIFY(!HistoryDetail(take, kToday).pane().downloadAvailable);
    }
    void defectFailedPaneOffersNoCopy() {
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Failed;
        QVERIFY(HistoryDetail(take, kToday).pane().copyText.isEmpty());
    }
    void defectStillFailedIsHiddenWhileRetrying() {
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Failed;
        take.canRetry = true;
        const HistoryPane pane = HistoryDetail(take, kToday, false, RetryStage::Retrying, true).pane();
        QCOMPARE(pane.failureTitle.english(), u"Kivi couldn\u2019t finish this take"_s);
    }

    void anUnfinishedTakeThatCannotBeRetriedHasNoFailureBar() {
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Unfinished;
        const HistoryPane pane = HistoryDetail(take, kToday).pane();
        QCOMPARE(pane.state, HistoryPaneState::Unfinished);
        QVERIFY(pane.hasText);
        QVERIFY(pane.failureTitle.isEmpty());
        QVERIFY(!pane.retryAvailable);
    }

    void retryIsOfferedOnlyWhileNothingIsRunning() {
        HistoryTake take = takeAt(9, 5);
        take.status = HistoryStatus::Failed;
        take.canRetry = true;
        QVERIFY(HistoryDetail(take, kToday).pane().retryAvailable);
        QVERIFY(HistoryDetail(take, kToday).pane().retryProgress.isEmpty());
        const HistoryPane waiting = HistoryDetail(take, kToday, false, RetryStage::Waiting).pane();
        QVERIFY(!waiting.retryAvailable);
        QCOMPARE(waiting.retryProgress.english(),
                 u"Waiting to retry. It starts when the take being retried now finishes."_s);
    }

    void aFailedTakeOffersTheRecordingOfAnyKind() {
        HistoryTake take = takeAt(9, 5);
        take.kind = HistoryKind::Edit;
        take.status = HistoryStatus::Failed;
        take.hasRetainedAudio = true;
        QVERIFY(HistoryDetail(take, kToday).pane().downloadAvailable);
    }

    void aConversationPaneShowsTheReplyWithoutAnOriginal() {
        HistoryTake take = takeAt(10, 30);
        take.kind = HistoryKind::HeyKivi;
        take.conversationCopyText = u"The reply text"_s;
        const HistoryPane pane = HistoryDetail(take, kToday).pane();
        QCOMPARE(pane.replyText, u"The reply text"_s);
        QCOMPARE(pane.copyText, u"The reply text"_s);
        QVERIFY(pane.outcomeText.isEmpty());
        QVERIFY(!pane.hasOriginal);
        QVERIFY(pane.originalText.isEmpty());
    }

    void anEmptyServerStatusStaysEmpty() {
        HistoryTake take = takeAt(10, 30);
        take.kind = HistoryKind::HeyKivi;
        take.conversationStatusText = QString();
        const HistoryPane pane = HistoryDetail(take, kToday).pane();
        QVERIFY(pane.muted);
        QVERIFY(pane.outcomeText.isEmpty());
        QVERIFY(pane.displayText.isEmpty());
        QVERIFY(pane.copyText.isEmpty());
    }

    void theSavedRecordingIsNamedAfterTheTake() {
        HistoryTake take = takeAt(9, 5);
        take.id = u"12345678-aaaa-bbbb-cccc-1234567890ab"_s;
        QCOMPARE(shown(HistoryDetail::fileName(take)), u"Kivi recording 12345678.wav"_s);
        QCOMPARE(HistoryDetail::saveTitle(take).english(), u"Save Kivi recording"_s);
        take.incompleteAudio = true;
        QCOMPARE(shown(HistoryDetail::fileName(take)), u"Kivi incomplete recording 12345678.wav"_s);
        QCOMPARE(HistoryDetail::saveTitle(take).english(), u"Save incomplete Kivi recording"_s);
        take.id = u"not-an-id"_s;
        QCOMPARE(shown(HistoryDetail::fileName(take)), u"Kivi incomplete recording audio.wav"_s);
    }

    void onlyAFailedSaveOrAMissingRecordingIsReported() {
        QVERIFY(HistoryDetail::exportError(HistoryExport::Saved).isEmpty());
        QCOMPARE(HistoryDetail::exportError(HistoryExport::Failed).english(),
                 u"Couldn\u2019t save the recording. Try again."_s);
        QCOMPARE(HistoryDetail::exportError(HistoryExport::Unavailable).english(),
                 u"That recording is no longer on this PC."_s);
        QCOMPARE(HistoryDetail::openError().english(), u"Couldn\u2019t open this take. Try again."_s);
    }
};

QTEST_GUILESS_MAIN(HistoryDetailTests)
#include "history_detail_tests.moc"
