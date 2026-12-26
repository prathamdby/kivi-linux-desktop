// Takes, retries and deletions, with the desktop, the account and the sessions
// played by the test.

#include "support/take_harness.h"

#include <QtTest>

using namespace support;
using kivi::take::Kind;
using kivi::take::Stage;
using Cue = CuePlayer::Cue;

namespace {

const AccountScope kOtherWorkspace{"user-1", "org-1", "workspace-2"};

QJsonObject cleanFormat(const QString &text) {
    return {{"formatted", text}, {"formatting_degraded", false}, {"output_suspect", false}};
}

QDateTime inMinutes(int minutes) {
    return QDateTime::currentDateTimeUtc().addSecs(minutes * 60);
}

// Starts an edit of the selected words and gets it as far as recording.
bool startEdit(TakeHarness &app) {
    return app.call(TakeCommand::EditStart) && app.untilListening();
}

// The words are spoken; the edit now waits for the rewritten text.
bool askForEdit(TakeHarness &app, const QString &instruction = "Make it shorter") {
    const int before = app.account.count("v1/edit");
    if (!app.call(TakeCommand::EditStop))
        return false;
    app.session()->answer(instruction);
    return app.account.count("v1/edit") == before + 1;
}

// A saved take that can be retried from its recording, or from its raw text only.
QString unfinishedTake(TakeHarness &app, bool recording, const QString &text = "Try again") {
    app.edit([&](Settings &all) { all.retainFailedTakeAudio = recording; });
    const QString id = app.dictate(text, true);
    app.edit([](Settings &all) { all.retainFailedTakeAudio = true; });
    return id;
}

// Starts a retry and brings it to `stage`. Requesting is a retry of raw text.
bool retryUntil(TakeHarness &app, const QString &takeId, Stage stage) {
    app.account.bearers.hold = stage == Stage::Authorizing;
    app.account.api.hold = stage == Stage::Requesting;
    if (!app.call(TakeCommand::Retry, takeId))
        return false;
    if (stage == Stage::Authorizing || stage == Stage::Requesting)
        return app.phase() == "connecting";
    if (!app.untilConnecting())
        return false;
    if (stage != Stage::Connecting)
        emit app.session()->listening();
    if (stage == Stage::Finishing)
        emit app.session()->finishing();
    return true;
}

void addRetryStages() {
    QTest::addColumn<Stage>("stage");
    QTest::newRow("authorizing") << Stage::Authorizing;
    QTest::newRow("connecting") << Stage::Connecting;
    QTest::newRow("replaying") << Stage::Listening;
    QTest::newRow("finishing") << Stage::Finishing;
    QTest::newRow("formatting raw text") << Stage::Requesting;
}

// Lets the retry in the slot succeed.
void finishRetry(TakeHarness &app, Stage stage, const QString &text) {
    app.account.answers["v1/format-preview"].json = cleanFormat(text);
    app.account.bearers.release();
    app.account.api.release();
    if (stage == Stage::Authorizing)
        QVERIFY(app.untilConnecting());
    if (stage != Stage::Requesting)
        app.session()->answer(text);
    QTRY_VERIFY(!app.state().retrying);
}

} // namespace

class TakeControllerTests : public QObject {
    Q_OBJECT

private slots:
    // Dictation

    void dictationFromStartToPaste() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.languageHint = "hi-IN";
            all.stylePreset = "casual";
            all.inputDevice = "usb-mic";
        });
        QSignalSpy history(app.controller.get(), &TakePort::historyChanged);
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.phase(), "connecting");
        QCOMPARE(app.cues, QList{Cue::Start});
        QVERIFY(app.ducked);

        QVERIFY(app.untilListening());
        const auto &config = app.session()->config;
        QVERIFY(app.session()->started);
        QCOMPARE(config.bearer, "org-jwt");
        QCOMPARE(config.languageHint, "hi-IN");
        QCOMPARE(config.stylePreset, "casual");
        QCOMPARE(config.inputDevice, "usb-mic");
        QCOMPARE(config.appName, "firefox");
        QCOMPARE(config.appClass, "firefox");
        QCOMPARE(config.windowTitle, "Chat");
        QVERIFY(config.formatting);
        QVERIFY(!config.incognito);
        QVERIFY(!config.replay);
        emit app.session()->partial("hello wor");
        QCOMPARE(app.state().partial, "hello wor");

        QVERIFY(app.call(TakeCommand::Stop));
        QCOMPARE(app.phase(), "finishing");
        QCOMPARE(app.cues, (QList{Cue::Start, Cue::Stop}));
        QVERIFY(!app.ducked);
        QVERIFY(app.session()->captureStopped);
        QVERIFY(app.session()->finished);

        const QString id = app.session()->id;
        app.session()->answer("Hello world", false, "formal");
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.cues, (QList{Cue::Start, Cue::Stop, Cue::Complete}));
        QCOMPARE(app.state().partial, "");
        QCOMPARE(app.state().lastText, "Hello world");
        QCOMPARE(app.state().lastRaw, "hello world");
        QCOMPARE(app.state().lastTakeId, id);
        QCOMPARE(app.state().lastTakeStatus, "complete");
        QVERIFY(!app.state().lastTakeRetryable);
        QCOMPARE(app.account.usageChanges, 1);
        QCOMPARE(history.count(), 1);

        const QVariantMap row = app.row(id);
        QCOMPARE(row.value("status").toString(), "complete");
        QCOMPARE(row.value("formatted_text").toString(), "Hello world");
        QCOMPARE(row.value("raw_text").toString(), "hello world");
        QCOMPARE(row.value("app_name").toString(), "firefox");
        QCOMPARE(row.value("style_preset").toString(), "formal");
        QCOMPARE(row.value("language_hint").toString(), "hi-IN");

        QCOMPARE(app.desktop.deliveries.size(), 1);
        const Delivery &delivery = app.desktop.deliveries.first();
        QCOMPARE(delivery.text, "Hello world");
        QCOMPARE(delivery.target->id, "0xabc");
        QVERIFY(delivery.autoPaste);
        QVERIFY(!delivery.pressReturn);
        QTRY_COMPARE(app.clipboard.count(), 1);
    }

    void dictationIntoKivisOwnWindowIsNotDelivered() {
        TakeHarness app;
        app.desktop.window = FocusedWindow{"kivi", "Kivi", "0x1", 1};
        const QString id = app.dictate("Hello");
        QCOMPARE(app.row(id).value("status").toString(), "complete");
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void aMicrophoneThatFailsAsItStopsEndsTheTake_data() {
        QTest::addColumn<bool>("screenContext");
        QTest::newRow("plain") << false;
        QTest::newRow("with the screen") << true;
    }

    void aMicrophoneThatFailsAsItStopsEndsTheTake() {
        QFETCH(bool, screenContext);
        TakeHarness app;
        app.edit([&](Settings &all) { all.screenContext = screenContext; });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.session()->failsOnStop = true;
        QVERIFY(app.call(TakeCommand::Stop));
        QCOMPARE(app.phase(), "idle");
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
    }

    void kivisOwnWindowIsNamedKivi() {
        TakeHarness app;
        app.desktop.window = FocusedWindow{"io.github.prathamdby.kivi", "History", "0x1", 1};
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QCOMPARE(app.session()->config.appName, "kivi");
        QCOMPARE(app.session()->config.appClass, "kivi");
        QCOMPARE(app.session()->config.windowTitle, "History");
        const QString id = app.session()->id;
        QVERIFY(app.call(TakeCommand::Stop));
        app.session()->answer("Hello");
        QCOMPARE(app.row(id).value("app_name").toString(), "kivi");
    }

    void anEditInKivisOwnWindowIsNamedKivi() {
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Shorter"}};
        app.desktop.window = FocusedWindow{"io.github.prathamdby.kivi", "History", "0x1", 1};
        QVERIFY(startEdit(app));
        QCOMPARE(app.session()->config.appName, "kivi");
        QCOMPARE(app.session()->config.windowTitle, "kivi");
        QVERIFY(askForEdit(app));
        const QJsonObject body = app.account.posts.last().body;
        QCOMPARE(body.value("app_name").toString(), "kivi");
        QCOMPARE(body.value("app_bundle_id").toString(), "kivi");
    }

    void screenContextIsSentOnlyWhenAllowed_data() {
        QTest::addColumn<bool>("enabled");
        QTest::addColumn<bool>("incognito");
        QTest::addColumn<QString>("app");
        QTest::addColumn<bool>("sent");
        QTest::newRow("on") << true << false << "firefox" << true;
        QTest::newRow("off") << false << false << "firefox" << false;
        QTest::newRow("incognito") << true << true << "firefox" << false;
        QTest::newRow("Kivi's own window") << true << false << "kivi" << false;
    }

    void screenContextIsSentOnlyWhenAllowed() {
        QFETCH(bool, enabled);
        QFETCH(bool, incognito);
        QFETCH(QString, app);
        QFETCH(bool, sent);
        TakeHarness kivi;
        kivi.edit([&](Settings &all) {
            all.screenContext = enabled;
            all.incognito = incognito;
        });
        kivi.desktop.window->appId = app;
        kivi.desktop.screen.hasFocusedField = true;
        QVERIFY(kivi.call(TakeCommand::Start));
        QVERIFY(kivi.untilListening());
        QVERIFY(kivi.call(TakeCommand::Stop));
        QVERIFY2(kivi.session()->captureStopped, "the microphone stays on while the screen is read");
        QTRY_VERIFY(kivi.session()->finished);
        QCOMPARE(kivi.session()->screen.hasFocusedField, sent);
    }

    void dictationStartReportsRefusal() {
        TakeHarness app;
        app.account.current.reset();
        for (const TakeCommand command :
             {TakeCommand::Start, TakeCommand::Toggle, TakeCommand::EditStart, TakeCommand::EditToggle}) {
            app.notices.shown.clear();
            const auto answered = app.send(command);
            QCOMPARE(answered->count, 1);
            QVERIFY(!answered->ok);
            QCOMPARE(answered->error, "Sign in with your Sarvam account first.");
            QCOMPARE(app.notices.shown, answered->error);
            QCOMPARE(app.phase(), "idle");
        }
        QVERIFY(app.cues.isEmpty());
    }

    void aRefusedTokenEndsTheDictation() {
        TakeHarness app;
        app.account.bearerError = "Your session expired";
        QVERIFY(app.call(TakeCommand::Start));
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown, "Your session expired");
        QCOMPARE(app.sessionCount(), 0);
        QVERIFY(app.rows().isEmpty());
        QVERIFY(!app.ducked);
    }

    void startWhileAuthorizingPlaysTheCueAgain() {
        TakeHarness app;
        app.account.bearers.hold = true;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.cues, (QList{Cue::Start, Cue::Start}));
        QCOMPARE(app.account.bearerRequests, 1);
        app.account.bearers.release();
        QTRY_COMPARE(app.sessionCount(), 1);
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.cues.size(), 2);
    }

    void toggleStopsWhileConnecting_data() {
        QTest::addColumn<TakeCommand>("command");
        QTest::newRow("dictation") << TakeCommand::Toggle;
        QTest::newRow("edit") << TakeCommand::EditToggle;
    }

    void toggleStopsWhileConnecting() {
        QFETCH(TakeCommand, command);
        TakeHarness app;
        app.account.bearers.hold = true;
        QVERIFY(app.call(command));
        QCOMPARE(app.phase(), "connecting");
        QVERIFY(app.call(command));
        QCOMPARE(app.phase(), "idle");
        app.account.bearers.release();
        QTest::qWait(20);
        QVERIFY2(app.sessionCount() == 0, "the second press started the microphone instead of stopping");
    }

    void speechEndedWhileTheSocketOpensIsKept() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilConnecting());
        QVERIFY(app.call(TakeCommand::Stop));
        QCOMPARE(app.phase(), "finishing");
        QVERIFY(app.session()->finished);
        emit app.session()->listening();
        QCOMPARE(app.phase(), "finishing");
        app.session()->answer("Quick");
        QCOMPARE(app.state().lastText, "Quick");
    }

    void startAfterCancelRecordsWhenTheFirstTokenFailsLate() {
        TakeHarness app;
        app.account.bearers.hold = true;
        app.account.bearerError = "Too late";
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.call(TakeCommand::Cancel));
        app.account.bearerError.clear();
        QVERIFY(app.call(TakeCommand::Start));
        app.account.bearers.release();
        QVERIFY(app.untilListening());
        QCOMPARE(app.sessionCount(), 1);
        QCOMPARE(app.notices.shown, "");
    }

    void theReplyToANewTakeNamesIt_data() {
        QTest::addColumn<bool>("edit");
        QTest::newRow("dictation") << false;
        QTest::newRow("edit") << true;
    }

    // Nothing has answered yet: the token and the window come later.
    void theReplyToANewTakeNamesIt() {
        QFETCH(bool, edit);
        TakeHarness app;
        app.account.bearers.hold = true;
        app.desktop.windows.hold = !edit;
        QVERIFY(app.call(edit ? TakeCommand::EditStart : TakeCommand::Start));
        const QString id = app.state().lastTakeId;
        QVERIFY(!id.isEmpty());
        app.desktop.windows.release();
        app.account.bearers.release();
        QTRY_COMPARE(app.sessionCount(), 1);
        QCOMPARE(app.session()->config.takeId, id);
        QCOMPARE(app.state().lastTakeId, id);
    }

    void aTakeThatNeverReachedTheServiceHasNoId_data() {
        QTest::addColumn<QString>("how");
        QTest::newRow("token refused") << "refused";
        QTest::newRow("stopped before it") << "stop";
        QTest::newRow("cancelled before it") << "cancel";
    }

    void aTakeThatNeverReachedTheServiceHasNoId() {
        QFETCH(QString, how);
        TakeHarness app;
        app.account.bearers.hold = true;
        if (how == "refused")
            app.account.bearerError = "Your session expired";
        QVERIFY(app.call(TakeCommand::Start));
        if (how == "stop")
            QVERIFY(app.call(TakeCommand::Stop));
        else if (how == "cancel")
            QVERIFY(app.call(TakeCommand::Cancel));
        else
            app.account.bearers.release();
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.state().lastTakeId, "");
    }

    void cancelLeavesNothingBehind_data() {
        QTest::addColumn<bool>("stopped");
        QTest::newRow("listening") << false;
        QTest::newRow("finishing") << true;
    }

    void cancelLeavesNothingBehind() {
        QFETCH(bool, stopped);
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        if (stopped)
            QVERIFY(app.call(TakeCommand::Stop));
        QPointer<FakeSession> session = app.session();
        QVERIFY(app.call(TakeCommand::Cancel));
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.cancelReason(0), "user");
        if (session)
            emit session->completed({"Late words", "late words", {}, false, false});
        QTRY_VERIFY(!session);
        QVERIFY(app.rows().isEmpty());
        QVERIFY(app.desktop.deliveries.isEmpty());
        QCOMPARE(app.state().lastText, "");
        QVERIFY(!app.ducked);
    }

    void cancelWhileIdleClearsTheError() {
        TakeHarness app;
        app.notices.shown = "Something went wrong";
        QVERIFY(app.call(TakeCommand::Cancel));
        QCOMPARE(app.notices.shown, "");
    }

    void failedDictationKeepsItsRecording_data() {
        QTest::addColumn<bool>("retained");
        QTest::newRow("kept") << true;
        QTest::newRow("retention off") << false;
    }

    void failedDictationKeepsItsRecording() {
        QFETCH(bool, retained);
        TakeHarness app;
        app.edit([&](Settings &all) { all.retainFailedTakeAudio = retained; });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        const QString id = app.session()->id;
        app.session()->fail("AUDIO_INCOMPLETE", "Lost some of it");
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown, "Lost some of it");
        QCOMPARE(app.state().lastTakeStatus, "failed");
        QCOMPARE(app.state().lastTakeRetryable, retained);
        QCOMPARE(app.row(id).value("status").toString(), "failed");
        QCOMPARE(app.row(id).value("error").toString(), "Lost some of it");
        QCOMPARE(app.recordings.contains(id), retained);
        QCOMPARE(app.controller->retryableTakes().contains(id), retained);
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void aRejectedTokenIsRefreshed() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.session()->fail("UNAUTHORIZED", "Sign in again");
        QCOMPARE(app.account.refreshes, 1);
    }

    void unsafeTextIsKeptButNotPasted() {
        TakeHarness app;
        const QString id = app.dictate("Half done", true);
        QCOMPARE(app.state().lastTakeStatus, "rawOnly");
        QCOMPARE(app.state().lastText, "half done");
        QCOMPARE(app.state().outputWarning, "Kivi couldn't finish polishing this take. Raw text kept in Kivi. "
                                            "Click Retry to finish.");
        QVERIFY(app.state().lastTakeRetryable);
        QCOMPARE(app.row(id).value("status").toString(), "rawOnly");
        QCOMPARE(app.row(id).value("raw_text").toString(), "half done");
        QCOMPARE(app.row(id).value("formatted_text").toString(), "");
        QVERIFY(app.recordings.contains(id));
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void onlyOneUnsafeFlagKeepsTheRawText_data() {
        QTest::addColumn<bool>("suspect");
        QTest::addColumn<bool>("degraded");
        QTest::addColumn<QString>("warning");
        QTest::newRow("suspect") << true << false
                                 << "Kivi couldn't safely finish this take. Raw text kept in Kivi. "
                                    "Click Retry to finish.";
        QTest::newRow("degraded") << false << true
                                  << "Kivi couldn't finish polishing this take. Raw text kept in Kivi. "
                                     "Click Retry to finish.";
    }

    void onlyOneUnsafeFlagKeepsTheRawText() {
        QFETCH(bool, suspect);
        QFETCH(bool, degraded);
        QFETCH(QString, warning);
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QVERIFY(app.call(TakeCommand::Stop));
        const QString id = app.session()->id;
        app.session()->answer("Half done", suspect, degraded, {});
        QCOMPARE(app.state().lastTakeStatus, "rawOnly");
        QCOMPARE(app.state().lastText, "half done");
        QCOMPARE(app.state().outputWarning, warning);
        QCOMPARE(app.row(id).value("raw_text").toString(), "half done");
        QCOMPARE(app.row(id).value("formatted_text").toString(), "");
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void anEditWithEitherUnsafeFlagIsNotPasted_data() {
        QTest::addColumn<bool>("suspect");
        QTest::addColumn<bool>("degraded");
        QTest::newRow("suspect") << true << false;
        QTest::newRow("degraded") << false << true;
    }

    void anEditWithEitherUnsafeFlagIsNotPasted() {
        QFETCH(bool, suspect);
        QFETCH(bool, degraded);
        TakeHarness app;
        QVERIFY(startEdit(app));
        QVERIFY(app.call(TakeCommand::EditStop));
        app.session()->answer("Shorter", suspect, degraded, {});
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown,
                 "Kivi couldn't safely finish your edit. Nothing was pasted. Try again.");
        QVERIFY(app.desktop.deliveries.isEmpty());
        QCOMPARE(app.account.count("v1/edit"), 0);
    }

    void aPasteThatFailsIsReportedForTheLastTakeOnly() {
        TakeHarness app;
        app.desktop.pasteResult = {false, false, Message::text("No paste")};
        app.desktop.pastes.hold = true;
        app.dictate("First");
        app.dictate("Second");
        app.desktop.pastes.release();
        QCOMPARE(app.notices.shown, "No paste");

        app.notices.shown.clear();
        app.desktop.pastes.hold = true;
        app.dictate("Third");
        QVERIFY(app.call(TakeCommand::Start));
        app.desktop.pastes.release();
        QCOMPARE(app.notices.shown, "");
    }

    void incognitoIsReadWhenTheTakeStarts_data() {
        QTest::addColumn<bool>("atStart");
        QTest::addColumn<bool>("fails");
        for (const bool atStart : {true, false})
            for (const bool fails : {true, false})
                QTest::addRow("%s, %s", atStart ? "switched off midway" : "switched on midway", fails ? "fails" : "succeeds")
                    << atStart << fails;
    }

    void incognitoIsReadWhenTheTakeStarts() {
        QFETCH(bool, atStart);
        QFETCH(bool, fails);
        TakeHarness app;
        app.edit([&](Settings &all) { all.incognito = atStart; });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QCOMPARE(app.session()->config.incognito, atStart);
        app.edit([&](Settings &all) { all.incognito = !atStart; });
        const QString id = app.session()->id;
        if (fails)
            app.session()->fail("ERROR", "No");
        else
            app.session()->answer("Secret");
        QCOMPARE(app.rows().isEmpty(), atStart);
        QCOMPARE(app.recordings.contains(id), fails && !atStart);
        QTest::qWait(20);
        QCOMPARE(app.clipboard.count(), !fails && !atStart ? 1 : 0);
    }

    void aTakeIsFiledUnderTheWorkspaceItStartedIn_data() {
        QTest::addColumn<bool>("edit");
        QTest::addColumn<bool>("fails");
        QTest::newRow("dictation") << false << false;
        QTest::newRow("failed dictation") << false << true;
        QTest::newRow("edit") << true << false;
    }

    void aTakeIsFiledUnderTheWorkspaceItStartedIn() {
        QFETCH(bool, edit);
        QFETCH(bool, fails);
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Edited"}};
        QVERIFY(app.call(edit ? TakeCommand::EditStart : TakeCommand::Start));
        QVERIFY(app.untilListening());
        const QString id = app.session()->id;
        app.useScope(kOtherWorkspace);
        app.controller->scopeChanged();
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::Stop));
        if (fails)
            app.session()->fail("ERROR", "No");
        else
            app.session()->answer("Words");
        QTRY_COMPARE(app.phase(), "idle");
        const auto row = app.history.find(id);
        QVERIFY(row);
        QCOMPARE(row->workspaceId, "workspace-1");
        QCOMPARE(row->orgId, "org-1");
        QVERIFY2(!app.controller->retryableTakes().contains(id), "another workspace's take is offered here");
        if (fails) {
            QJsonObject meta;
            QVERIFY(app.recordings.load(id, nullptr, &meta));
            QCOMPARE(meta.value("workspaceId").toString(), "workspace-1");
        }
    }

    // Voice send

    void voiceSend_data() {
        QTest::addColumn<QString>("app");
        QTest::addColumn<bool>("terminals");
        QTest::addColumn<QString>("final");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("enter");
        QTest::addColumn<QString>("warning"); // part of it
        QTest::newRow("sent") << "firefox" << false << "Hello, send." << "Hello" << true << "";
        QTest::newRow("word gone") << "firefox" << false << "Hello there" << "Hello there" << false
                                   << "did not end with it";
        QTest::newRow("terminal") << "kitty" << false << "Term, send" << "Term" << false << "terminal";
        QTest::newRow("terminal allowed") << "kitty" << true << "Term, send" << "Term" << true << "";
        QTest::newRow("only the word") << "firefox" << false << "send" << "" << true << "";
    }

    void voiceSend() {
        QFETCH(QString, app);
        QFETCH(bool, terminals);
        QFETCH(QString, final);
        QFETCH(QString, text);
        QFETCH(bool, enter);
        QFETCH(QString, warning);
        TakeHarness kivi;
        kivi.desktop.window->appId = app;
        kivi.edit([&](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
            all.voiceSendAllowTerminals = terminals;
        });
        QVERIFY(kivi.call(TakeCommand::Start));
        QVERIFY(kivi.untilListening());
        QTest::qWait(10);
        const QString id = kivi.session()->id;
        emit kivi.session()->partial("hello send");
        QCOMPARE(kivi.phase(), "finishing");
        kivi.session()->answer(final);
        QCOMPARE(kivi.state().lastText, text);
        QCOMPARE(kivi.desktop.deliveries.size(), 1);
        QCOMPARE(kivi.desktop.deliveries.first().text, text);
        QCOMPARE(kivi.desktop.deliveries.first().pressReturn, enter);
        if (warning.isEmpty())
            QCOMPARE(kivi.state().outputWarning, "");
        else
            QVERIFY2(kivi.state().outputWarning.contains(warning), qPrintable(kivi.state().outputWarning));
        QCOMPARE(kivi.row(id).isEmpty(), text.isEmpty());
        QCOMPARE(kivi.row(id).value("formatted_text").toString(), text);
    }

    void theFieldIsCheckedBeforeListening() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
        });
        app.desktop.focuses.hold = true;
        QVERIFY(app.call(TakeCommand::Start));
        QTRY_COMPARE(app.desktop.focuses.waiting(), 1);
        QTest::qWait(10);
        QCOMPARE(app.sessionCount(), 0);
        QCOMPARE(app.phase(), "connecting");
        app.desktop.focuses.release();
        QCOMPARE(app.sessionCount(), 1);
        emit app.session()->listening();
        emit app.session()->partial("send");
        QCOMPARE(app.phase(), "finishing");
    }

    void voiceSendWaitsForAFieldItKnowsIsSafe() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
        });
        app.desktop.focus = Kivi::SensitiveFocus::Unknown;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QTest::qWait(10);
        emit app.session()->partial("hello send");
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::Stop));
        app.session()->answer("Hello, send");
        QCOMPARE(app.desktop.deliveries.first().text, "Hello, send");
        QVERIFY(!app.desktop.deliveries.first().pressReturn);
    }

    void voiceSendWithoutAutoStopWaitsForStop() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
            all.voiceSendAutoStop = false;
        });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QTest::qWait(10);
        emit app.session()->partial("hello send");
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::Stop));
        app.session()->answer("Done, send");
        QCOMPARE(app.desktop.deliveries.first().text, "Done");
        QVERIFY(app.desktop.deliveries.first().pressReturn);
    }

    void onlyTheWordWithoutEnterDeliversNothing() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
            all.voiceSendPressEnter = false;
        });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QTest::qWait(10);
        emit app.session()->partial("send");
        app.session()->answer("send");
        QVERIFY(app.desktop.deliveries.isEmpty());
        QVERIFY(app.rows().isEmpty());
        QVERIFY(!app.state().outputWarning.isEmpty());
    }

    // Hey Kivi

    void editFromSelectionToPaste() {
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Shorter"}};
        QVERIFY(startEdit(app));
        QVERIFY(!app.session()->config.formatting);
        QCOMPARE(app.session()->config.stylePreset, "");
        QCOMPARE(app.session()->config.windowTitle, "firefox");
        const QString id = app.session()->id;
        QVERIFY(askForEdit(app));
        QCOMPARE(app.phase(), "finishing");
        const QJsonObject body = app.account.posts.last().body;
        QCOMPARE(body.value("text").toString(), "selected words");
        QCOMPARE(body.value("edit_request_text").toString(), "Make it shorter");
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.cues, (QList{Cue::Start, Cue::Stop, Cue::Complete}));
        QCOMPARE(app.state().lastText, "Shorter");
        QCOMPARE(app.row(id).value("mode").toString(), "edit");
        QCOMPARE(app.row(id).value("raw_text").toString(), "Make it shorter");
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Shorter");
        QCOMPARE(app.desktop.deliveries.first().target->id, "0xabc");
    }

    void editNeedsSelectedText_data() {
        QTest::addColumn<bool>("sensitive");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("error");
        QTest::newRow("password") << true << "" << "Kivi doesn't edit passwords or sensitive fields.";
        QTest::newRow("nothing") << false << " " << "Select the text you want to edit first.";
    }

    void editNeedsSelectedText() {
        QFETCH(bool, sensitive);
        QFETCH(QString, text);
        QFETCH(QString, error);
        TakeHarness app;
        const QString id = unfinishedTake(app, true);
        QVERIFY(retryUntil(app, id, Stage::Listening));
        app.desktop.selected = {sensitive, text};
        const auto answered = app.send(TakeCommand::EditStart);
        QTRY_COMPARE(answered->count, 1);
        QVERIFY(!answered->ok);
        QCOMPARE(answered->error, error);
        QCOMPARE(app.notices.shown, error);
        QVERIFY2(app.state().retrying, "a refused edit stopped the retry");
        QCOMPARE(app.phase(), "listening");
    }

    void editThatFailsOnlyShowsWhy_data() {
        QTest::addColumn<QString>("how");
        QTest::addColumn<QString>("error");
        QTest::newRow("session") << "session" << "No";
        QTest::newRow("unsafe") << "unsafe"
                                << "Kivi couldn't safely finish your edit. Nothing was pasted. Try again.";
        QTest::newRow("no words") << "silence" << "I didn't catch the edit instruction. Try again.";
        QTest::newRow("refused") << "refused" << "Server said no";
        QTest::newRow("empty") << "empty" << "Kivi returned an empty edit.";
    }

    void editThatFailsOnlyShowsWhy() {
        QFETCH(QString, how);
        QFETCH(QString, error);
        TakeHarness app;
        if (how == "refused")
            app.account.answers["v1/edit"] = {false, {}, "Server said no"};
        QVERIFY(startEdit(app));
        QVERIFY(app.call(TakeCommand::EditStop));
        if (how == "session")
            app.session()->fail("ERROR", "No");
        else if (how == "silence")
            app.session()->answer(" ");
        else
            app.session()->answer("Shorter", how == "unsafe");
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown, error);
        QVERIFY(app.rows().isEmpty());
        QVERIFY(app.desktop.deliveries.isEmpty());
        QVERIFY(app.controller->retryableTakes().isEmpty());
    }

    void editIsRefusedDuringADictation_data() {
        QTest::addColumn<QString>("stage");
        QTest::newRow("authorizing") << "authorizing";
        QTest::newRow("connecting") << "connecting";
        QTest::newRow("listening") << "listening";
        QTest::newRow("finishing") << "finishing";
    }

    void editIsRefusedDuringADictation() {
        QFETCH(QString, stage);
        TakeHarness app;
        if (stage == "authorizing")
            app.account.bearers.hold = true;
        QVERIFY(app.call(TakeCommand::Start));
        if (stage != "authorizing")
            QVERIFY(app.untilConnecting());
        if (stage == "listening" || stage == "finishing")
            emit app.session()->listening();
        if (stage == "finishing")
            QVERIFY(app.call(TakeCommand::Stop));
        const QString phase = app.phase();
        const int sessions = app.sessionCount();
        for (const TakeCommand command : {TakeCommand::EditStart, TakeCommand::EditToggle}) {
            const auto answered = app.send(command);
            QVERIFY(answered->count == 1 && !answered->ok);
            QCOMPARE(answered->error, "finish dictating first");
        }
        QCOMPARE(app.phase(), phase);
        QCOMPARE(app.sessionCount(), sessions);
        QCOMPARE(app.desktop.selectionReads, 0);
        if (stage == "authorizing") {
            app.account.bearers.release();
            QVERIFY(app.untilListening());
        } else if (stage == "connecting") {
            emit app.session()->listening();
        }
        app.session()->answer("My words");
        QCOMPARE(app.state().lastText, "My words");
        QCOMPARE(app.account.count("v1/edit"), 0);
    }

    void theDictationKeySubmitsAnEdit_data() {
        QTest::addColumn<TakeCommand>("command");
        QTest::newRow("start") << TakeCommand::Start;
        QTest::newRow("toggle") << TakeCommand::Toggle;
    }

    void theDictationKeySubmitsAnEdit() {
        QFETCH(TakeCommand, command);
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Edited"}};
        app.account.api.hold = true;
        QVERIFY(startEdit(app));
        QVERIFY(app.call(command));
        QCOMPARE(app.phase(), "finishing");
        app.session()->answer("Make it shorter");
        QCOMPARE(app.account.count("v1/edit"), 1);
        QVERIFY(app.call(command));
        QCOMPARE(app.phase(), "finishing");
        app.account.api.release();
        QCOMPARE(app.state().lastText, "Edited");
        QCOMPARE(app.sessionCount(), 1);
    }

    void theDictationKeySubmitsAConnectingEdit_data() {
        QTest::addColumn<TakeCommand>("command");
        QTest::newRow("start") << TakeCommand::Start;
        QTest::newRow("toggle") << TakeCommand::Toggle;
    }

    void theDictationKeySubmitsAConnectingEdit() {
        QFETCH(TakeCommand, command);
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Edited"}};
        QVERIFY(app.call(TakeCommand::EditStart));
        QVERIFY(app.untilConnecting());
        QCOMPARE(app.phase(), "connecting");
        QVERIFY(app.call(command));
        QCOMPARE(app.phase(), "finishing");
        QVERIFY(app.session()->finished);
        app.session()->answer("Make it shorter");
        QTRY_COMPARE(app.account.count("v1/edit"), 1);
        QTRY_COMPARE(app.state().lastText, "Edited");
    }

    void commandsWaitWhileTheSelectionIsRead() {
        TakeHarness app;
        app.desktop.selections.hold = true;
        const auto edit = app.send(TakeCommand::EditStart);
        QTRY_COMPARE(app.desktop.selections.waiting(), 1);
        const auto cancel = app.send(TakeCommand::Cancel);
        const auto start = app.send(TakeCommand::Start);
        QCOMPARE(edit->count + cancel->count + start->count, 0);
        QCOMPARE(app.phase(), "idle");
        app.desktop.selections.release();
        QVERIFY(edit->ok && cancel->ok && start->ok);
        QCOMPARE(edit->count + cancel->count + start->count, 3);
        QVERIFY(app.untilListening());
        QVERIFY2(app.session()->config.formatting, "the dictation asked for last should be the one running");
        QCOMPARE(app.sessionCount(), 1);
    }

    void signOutAnswersWhatIsWaiting() {
        TakeHarness app;
        app.desktop.selections.hold = true;
        const auto edit = app.send(TakeCommand::EditToggle);
        const auto start = app.send(TakeCommand::Start);
        const auto retry = app.send(TakeCommand::Retry, "take-1");
        QTRY_COMPARE(app.desktop.selections.waiting(), 1);
        app.account.current.reset();
        app.controller->signedOut();
        QCOMPARE(edit->count, 1);
        QCOMPARE(start->count, 1);
        QCOMPARE(start->error, "Sign in with your Sarvam account first.");
        QCOMPARE(retry->count, 1);
        QCOMPARE(retry->error, "Sign in to retry a failed dictation.");
        QVERIFY(!edit->ok && !start->ok);
        app.desktop.selections.release();
        QTest::qWait(10);
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(edit->count, 1);
    }

    // Retries

    void aRetryIsSavedAndNeverPasted_data() { addRetryStages(); }

    void aRetryIsSavedAndNeverPasted() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        app.cues.clear();
        QVERIFY(app.controller->retryableTakes().contains(id));
        QVERIFY(retryUntil(app, id, stage));
        QVERIFY(app.state().retrying);
        if (stage != Stage::Authorizing && stage != Stage::Requesting) {
            QCOMPARE(app.session()->config.takeId, id);
            QCOMPARE(app.session()->config.replay->pcm, QByteArray(640, 'a'));
        }
        finishRetry(app, stage, "Polished");
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.rows().size(), 1);
        QCOMPARE(app.row(id).value("status").toString(), "complete");
        QCOMPARE(app.row(id).value("formatted_text").toString(), "Polished");
        QCOMPARE(app.state().lastText, "Polished");
        QVERIFY(!app.recordings.contains(id));
        QVERIFY(!app.controller->retryableTakes().contains(id));
        QVERIFY(app.desktop.deliveries.isEmpty());
        QVERIFY2(app.cues.isEmpty(), "a retry from a list plays no sound");
    }

    void stopAndCancelLeaveARetryRunning_data() { addRetryStages(); }

    void stopAndCancelLeaveARetryRunning() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        QVERIFY(retryUntil(app, id, stage));
        const QString phase = app.phase();
        for (const TakeCommand command :
             {TakeCommand::Stop, TakeCommand::Cancel, TakeCommand::EditStop, TakeCommand::EditCancel})
            QVERIFY(app.call(command));
        QCOMPARE(app.phase(), phase);
        QVERIFY(app.state().retrying);
        finishRetry(app, stage, "Polished");
        QCOMPARE(app.row(id).value("status").toString(), "complete");
        QVERIFY(app.desktop.deliveries.isEmpty());
        const QString next = unfinishedTake(app, true);
        QVERIFY2(app.call(TakeCommand::Retry, next), "Retry is blocked afterwards");
        QVERIFY(app.untilConnecting());
    }

    void toggleDuringRetryStartsDictation_data() { addRetryStages(); }

    void toggleDuringRetryStartsDictation() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString waiting = unfinishedTake(app, true, "Older");
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        QVERIFY(retryUntil(app, id, stage));
        QVERIFY(app.call(TakeCommand::Retry, waiting));
        QVERIFY(app.call(TakeCommand::Toggle));
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.phase(), "connecting");
        app.account.bearers.release();
        app.account.api.release();
        QVERIFY(app.untilListening());
        QVERIFY(!app.session()->config.replay);
        app.session()->answer("New words");
        QCOMPARE(app.state().lastText, "New words");
        QTest::qWait(20);
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.row(id).value("status").toString(), "rawOnly");
        QCOMPARE(app.controller->retryableTakes(), (QSet{waiting, id}));
    }

    void anEditReplacesARetry() {
        TakeHarness app;
        const QString id = unfinishedTake(app, true);
        QVERIFY(retryUntil(app, id, Stage::Listening));
        const int retry = app.sessionCount() - 1;
        QVERIFY(startEdit(app));
        QCOMPARE(app.cancelReason(retry), "new_edit");
        QVERIFY(!app.state().retrying);
        QVERIFY(app.controller->retryableTakes().contains(id));
    }

    void editToggleKeepsPendingEditDuringRetry() {
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Edited words"}};
        const QString id = unfinishedTake(app, true);
        const int before = app.sessionCount();
        QVERIFY(startEdit(app));
        app.account.api.hold = true;
        QVERIFY(askForEdit(app));
        QVERIFY(app.call(TakeCommand::Retry, id));
        QVERIFY(app.state().retrying);
        QVERIFY(app.call(TakeCommand::EditToggle));
        QCOMPARE(app.phase(), "finishing");
        QCOMPARE(app.sessionCount(), before + 1);

        app.account.api.release();
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Edited words");
        QVERIFY(app.untilConnecting());
        QCOMPARE(app.session()->config.takeId, id);
        app.session()->answer("Try again");
        QCOMPARE(app.row(id).value("status").toString(), "complete");
        QCOMPARE(app.desktop.deliveries.size(), 1);
    }

    void retriesWaitForTheDictation() {
        TakeHarness app;
        const QString first = unfinishedTake(app, true, "First");
        const QString second = unfinishedTake(app, true, "Second");
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QVERIFY(app.call(TakeCommand::Retry, second));
        QVERIFY(app.call(TakeCommand::Retry, second));
        QVERIFY(app.call(TakeCommand::RetryAll));
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::Cancel));
        for (const QString &id : {second, first}) {
            QVERIFY(app.untilConnecting());
            QCOMPARE(app.session()->config.takeId, id);
            app.session()->answer("Done");
        }
        QVERIFY(!app.state().retrying);
        QVERIFY(app.controller->retryableTakes().isEmpty());
    }

    void retryRefusals() {
        TakeHarness app;
        const QString done = app.dictate("Done");
        const auto refused = [&](TakeCommand command, const QString &id) {
            const auto answered = app.send(command, id);
            return answered->ok ? QString("accepted") : answered->error;
        };
        QCOMPARE(refused(TakeCommand::Retry, ""), "There is nothing to retry.");
        QCOMPARE(refused(TakeCommand::Retry, "gone"), "This failed dictation is no longer available to retry.");
        QCOMPARE(refused(TakeCommand::RetryAll, ""), "There are no failed dictations to retry.");
        QVERIFY(!app.controller->retryableTakes().contains(done));
        app.account.current.reset();
        QCOMPARE(refused(TakeCommand::Retry, done), "Sign in to retry a failed dictation.");
        QCOMPARE(refused(TakeCommand::RetryAll, ""), "Sign in to retry failed dictations.");
    }

    void aFailedRetryCanBeTriedAgain_data() {
        QTest::addColumn<bool>("recording");
        QTest::newRow("recording") << true;
        QTest::newRow("raw text") << false;
    }

    void aFailedRetryCanBeTriedAgain() {
        QFETCH(bool, recording);
        TakeHarness app;
        const QString id = unfinishedTake(app, recording);
        app.account.answers["v1/format-preview"] = {false, {}, "Still no"};
        QVERIFY(app.call(TakeCommand::Retry, id));
        if (recording) {
            QVERIFY(app.untilConnecting());
            app.session()->fail("ERROR", "Still no");
        }
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown, "Still no");
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.recordings.contains(id), recording);
        QVERIFY(app.controller->retryableTakes().contains(id));
        QVERIFY(app.call(TakeCommand::Retry, id));
    }

    void retryUsesResolvedStylePreset_data() {
        QTest::addColumn<bool>("recording");
        QTest::addColumn<QString>("resolved");
        QTest::addColumn<QString>("settingAtTake");
        QTest::addColumn<QString>("settingAtRetry");
        QTest::addColumn<QString>("expected");
        for (const bool recording : {false, true}) {
            const QByteArray from = recording ? "recording, " : "raw text, ";
            QTest::newRow(from + "resolved by server") << recording << "formal" << "casual" << "casual" << "formal";
            QTest::newRow(from + "none sent") << recording << "" << "formal" << "formal" << "formal";
            QTest::newRow(from + "setting chosen later") << recording << "" << "" << "formal" << "formal";
        }
    }

    void retryUsesResolvedStylePreset() {
        QFETCH(bool, recording);
        QFETCH(QString, resolved);
        QFETCH(QString, settingAtTake);
        QFETCH(QString, settingAtRetry);
        QFETCH(QString, expected);
        TakeHarness app;
        app.edit([&](Settings &all) {
            all.stylePreset = settingAtTake;
            all.retainFailedTakeAudio = recording;
        });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        const QString id = app.session()->id;
        app.session()->answer("Hello", true, resolved);
        app.edit([&](Settings &all) { all.stylePreset = settingAtRetry; });
        app.account.answers["v1/format-preview"].json = cleanFormat("Hello");
        QVERIFY(app.call(TakeCommand::Retry, id));
        if (recording) {
            QVERIFY(app.untilConnecting());
            QCOMPARE(app.session()->config.stylePreset, expected);
            app.session()->answer("Hello");
        } else {
            QCOMPARE(app.account.posts.last().body.value("base_preset").toString(), expected);
        }
        QTRY_COMPARE(app.row(id).value("status").toString(), "complete");
        QCOMPARE(app.row(id).value("style_preset").toString(), expected);
    }

    void retentionTurnedOffDuringARetry_data() { addRetryStages(); }

    void retentionTurnedOffDuringARetry() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        QVERIFY(retryUntil(app, id, stage));
        app.edit([](Settings &all) { all.retainFailedTakeAudio = false; });
        app.recordings.clearAll();
        app.controller->recordingsDiscarded();
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.phase(), "idle");
        app.account.bearers.release();
        app.account.api.release();
        QTest::qWait(20);
        QCOMPARE(app.row(id).value("status").toString(), "rawOnly");
        QVERIFY(app.controller->retryableTakes().contains(id));
        app.account.answers["v1/format-preview"].json = cleanFormat("Polished");
        QVERIFY2(app.call(TakeCommand::Retry, id), "Retry is blocked");
        QTRY_COMPARE(app.row(id).value("status").toString(), "complete");
    }

    void retentionTurnedOffDuringADictation() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.edit([](Settings &all) { all.retainFailedTakeAudio = false; });
        app.controller->recordingsDiscarded();
        QCOMPARE(app.phase(), "listening");
        const QString id = app.session()->id;
        app.session()->fail("ERROR", "No");
        QVERIFY(!app.recordings.contains(id));
    }

    void aWorkspaceChangeStopsRetries_data() { addRetryStages(); }

    void aWorkspaceChangeStopsRetries() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString waiting = unfinishedTake(app, true, "Older");
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        QVERIFY(retryUntil(app, id, stage));
        QVERIFY(app.call(TakeCommand::Retry, waiting));
        app.useScope(kOtherWorkspace);
        app.controller->scopeChanged();
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.phase(), "idle");
        app.account.bearers.release();
        app.account.api.release();
        QTest::qWait(20);
        QCOMPARE(app.phase(), "idle");
        QVERIFY(app.controller->retryableTakes().isEmpty());
        QVERIFY(!app.call(TakeCommand::Retry, id));
        QVERIFY(!app.call(TakeCommand::RetryAll));
        QCOMPARE(app.row(id).value("status").toString(), "rawOnly");
        QCOMPARE(app.history.find(id)->workspaceId, "workspace-1");
        app.useScope({"user-1", "org-1", "workspace-1"});
        app.controller->scopeChanged();
        QCOMPARE(app.controller->retryableTakes(), (QSet{waiting, id}));
    }

    // The take was not private, so its row is updated whatever Incognito says now.
    void incognitoDoesNotHideARetriedTake_data() { addRetryStages(); }

    void incognitoDoesNotHideARetriedTake() {
        QFETCH(Stage, stage);
        TakeHarness app;
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        app.edit([](Settings &all) { all.incognito = true; });
        QVERIFY(retryUntil(app, id, stage));
        finishRetry(app, stage, "Polished");
        QCOMPARE(app.row(id).value("status").toString(), "complete");
        QCOMPARE(app.row(id).value("formatted_text").toString(), "Polished");
    }

    void aRecordingWithoutDetailsIsRetriedFromItsRow() {
        TakeHarness app;
        const QString id = unfinishedTake(app, true);
        QVERIFY(QFile::remove(app.recordings.directory() + '/' + id + ".json"));
        QVERIFY(app.controller->retryableTakes().contains(id));
        QVERIFY(app.call(TakeCommand::Retry, id));
        QVERIFY(app.untilConnecting());
        QCOMPARE(app.session()->config.replay->pcm, QByteArray(640, 'a'));
        QCOMPARE(app.session()->config.appName, "firefox");
        app.session()->answer("Polished");
        QCOMPARE(app.row(id).value("status").toString(), "complete");
    }

    void anotherAccountsRecordingIsRefused() {
        TakeHarness app;
        const QString id = unfinishedTake(app, true);
        app.useScope({"user-2", "org-1", "workspace-1"});
        QVERIFY(app.controller->retryableTakes().isEmpty());
        QVERIFY(!app.call(TakeCommand::Retry, id));
        QVERIFY(QFile::remove(app.recordings.directory() + '/' + id + ".json"));
        QVERIFY(!app.call(TakeCommand::Retry, id));
    }

    void takesFromBeforeWorkspacesCanStillBeRetried() {
        TakeHarness app;
        TakeRecord old;
        old.id = "old-take";
        old.createdAt = QDateTime::currentDateTimeUtc();
        old.ownerId = "user-1";
        old.status = "rawOnly";
        old.rawText = "old words";
        QVERIFY(app.history.add(old));
        app.account.answers["v1/format-preview"].json = cleanFormat("Old words");
        QCOMPARE(app.controller->retryableTakes(), QSet<QString>{"old-take"});
        QVERIFY(app.call(TakeCommand::RetryAll));
        QTRY_COMPARE(app.row("old-take").value("status").toString(), "complete");
    }

    // Deletions and sign-out

    void deletedTakeStaysDeletedDuringRetry_data() {
        QTest::addColumn<Stage>("stage");
        QTest::addColumn<QString>("how");
        for (const char *how : {"delete", "clear", "receipt"}) {
            QTest::addRow("%s, authorizing", how) << Stage::Authorizing << how;
            QTest::addRow("%s, replaying", how) << Stage::Listening << how;
            QTest::addRow("%s, formatting raw text", how) << Stage::Requesting << how;
        }
    }

    void deletedTakeStaysDeletedDuringRetry() {
        QFETCH(Stage, stage);
        QFETCH(QString, how);
        TakeHarness app;
        const QString id = unfinishedTake(app, stage != Stage::Requesting);
        app.account.answers["v1/format-preview"].json = cleanFormat("Delete me");
        QVERIFY(retryUntil(app, id, stage));
        if (how == "delete")
            app.deleteTake(id);
        else if (how == "clear")
            app.clearHistory();
        else
            app.purge({"user-1", "receipt-1", inMinutes(2), {}, {}, true});
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.state().partial, "");
        app.account.bearers.release();
        app.account.api.release();
        QTest::qWait(20);
        QVERIFY2(app.rows().isEmpty(), "the retry put the deleted take back in history");
        QVERIFY(app.desktop.deliveries.isEmpty());
        QVERIFY(!app.state().lastTakeRetryable);
        if (how == "receipt") {
            QCOMPARE(app.state().lastText, "");
            QCOMPARE(app.state().lastTakeId, "");
        }
    }

    void deletingDuringRetryAllMovesOn_data() {
        QTest::addColumn<bool>("deleteRunning");
        QTest::newRow("the running take") << true;
        QTest::newRow("a waiting take") << false;
    }

    void deletingDuringRetryAllMovesOn() {
        QFETCH(bool, deleteRunning);
        TakeHarness app;
        const QString older = unfinishedTake(app, false, "Older");
        QTest::qWait(5);
        const QString newer = unfinishedTake(app, false, "Newer");
        app.account.answers["v1/format-preview"].json = cleanFormat("Polished");
        app.account.api.hold = true;
        QVERIFY(app.call(TakeCommand::RetryAll));
        QCOMPARE(app.account.count("v1/format-preview"), 1);
        app.deleteTake(deleteRunning ? newer : older);
        app.account.api.release();
        QTRY_VERIFY(!app.state().retrying);
        QCOMPARE(app.account.count("v1/format-preview"), deleteRunning ? 2 : 1);
        QCOMPARE(app.rows().size(), 1);
        QCOMPARE(app.row(deleteRunning ? older : newer).value("status").toString(), "complete");
        QCOMPARE(app.notices.shown, "");
    }

    void deletedRetryLeavesTheNextSignInAlone() {
        TakeHarness app;
        const QString older = unfinishedTake(app, true, "Older");
        QTest::qWait(5);
        const QString newer = unfinishedTake(app, true, "Newer");
        app.account.bearers.hold = true;
        app.account.bearerError = "Failed late";
        QVERIFY(app.call(TakeCommand::RetryAll));
        app.account.bearerError.clear();
        app.deleteTake(newer);
        app.account.bearers.release();
        QVERIFY(app.untilConnecting());
        QCOMPARE(app.session()->config.takeId, older);
        app.session()->answer("Polished");
        QCOMPARE(app.row(older).value("status").toString(), "complete");
        QCOMPARE(app.notices.shown, "");
    }

    void completedDeletionClearsLastDictation() {
        TakeHarness app;
        app.dictate("Deleted words");
        app.purge({"user-1", "receipt-1", inMinutes(2), {}, {}, true});
        QCOMPARE(app.state().lastText, "");
        QCOMPARE(app.state().lastRaw, "");
        QCOMPARE(app.state().lastTakeId, "");
    }

    void completedDeletionKeepsNewerDictation_data() {
        QTest::addColumn<bool>("incognito");
        QTest::newRow("saved") << false;
        QTest::newRow("incognito") << true;
    }

    void completedDeletionKeepsNewerDictation() {
        QFETCH(bool, incognito);
        TakeHarness app;
        app.edit([&](Settings &all) { all.incognito = incognito; });
        const QString id = app.dictate("Newer words");
        app.purge({"user-1", "receipt-7", inMinutes(-1), {}, {}, true});
        QCOMPARE(app.state().lastText, "Newer words");
        QCOMPARE(app.state().lastTakeId, id);
    }

    void completedDeletionKeepsDictationInProgress() {
        TakeHarness app;
        app.dictate("Earlier words");
        QTest::qWait(5);
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.purge({"user-1", "receipt-5", QDateTime::currentDateTimeUtc(), {}, {}, true});
        QCOMPARE(app.state().lastText, "");
        QCOMPARE(app.phase(), "listening");
        QTest::qWait(5);
        const QString id = app.session()->id;
        app.session()->answer("Later words");
        QCOMPARE(app.state().lastText, "Later words");
        QCOMPARE(app.rows().size(), 1);
        QCOMPARE(app.state().lastTakeId, id);
    }

    void workspaceDeletionClearsOnlyItsLastDictation_data() {
        QTest::addColumn<QString>("workspace");
        QTest::addColumn<QString>("remaining");
        QTest::newRow("this workspace") << "workspace-1" << "";
        QTest::newRow("another workspace") << "workspace-2" << "Kept words";
    }

    void workspaceDeletionClearsOnlyItsLastDictation() {
        QFETCH(QString, workspace);
        TakeHarness app;
        app.dictate("Kept words");
        app.purge({"user-1", "receipt-6", inMinutes(2), "org-1", workspace, false});
        QTEST(app.state().lastText, "remaining");
    }

    void signOutClearsLastDictation() {
        TakeHarness app;
        const QString id = unfinishedTake(app, true, "Private words");
        QVERIFY(app.call(TakeCommand::Retry, id));
        QVERIFY(app.untilConnecting());
        const int running = app.sessionCount() - 1;
        app.notices.shown = "Could not paste the text.";
        app.account.current.reset();
        app.controller->signedOut();
        QCOMPARE(app.cancelReason(running), "sign_out");
        QCOMPARE(app.notices.shown, "");
        const TakeSnapshot state = app.state();
        QCOMPARE(state.phase, "idle");
        QCOMPARE(state.lastText, "");
        QCOMPARE(state.lastRaw, "");
        QCOMPARE(state.lastTakeId, "");
        QCOMPARE(state.outputWarning, "");
        QVERIFY(!state.retrying && !state.lastTakeRetryable);
    }

    void destroyingTheControllerStopsEverything() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.controller.reset();
        QCOMPARE(app.cancelReason(0), "shutdown");
    }

    void aFailedRecordingRetryKeepsItsRawText() {
        TakeHarness app;
        const QString id = unfinishedTake(app, true, "Try again");
        QCOMPARE(app.row(id).value("raw_text").toString(), "try again");
        QVERIFY(retryUntil(app, id, Stage::Listening));
        app.session()->fail("ERROR", "Still no");
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.row(id).value("status").toString(), "failed");
        QCOMPARE(app.row(id).value("raw_text").toString(), "try again");
        QVERIFY(app.recordings.contains(id));
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void aPasteAfterTheAccountChanges_data() {
        QTest::addColumn<QString>("userId");
        QTest::addColumn<int>("saved");
        QTest::newRow("same user") << "user-1" << 1;
        QTest::newRow("another user") << "user-2" << 0;
    }

    void aPasteAfterTheAccountChanges() {
        QFETCH(QString, userId);
        QFETCH(int, saved);
        TakeHarness app;
        app.edit([](Settings &all) { all.autoPaste = true; });
        app.desktop.pastes.hold = true;
        QVERIFY(!app.dictate("Hello").isEmpty());
        app.account.current = AccountScope{userId, "org-1", "workspace-1"};
        app.desktop.pastes.release();
        QCOMPARE(app.clipboard.count(), saved);
    }

    void anUncleanFormatPreviewKeepsTheRawText_data() {
        QTest::addColumn<QString>("how");
        QTest::newRow("degraded") << "degraded";
        QTest::newRow("suspect") << "suspect";
        QTest::newRow("degraded flag missing") << "no degraded";
        QTest::newRow("suspect flag missing") << "no suspect";
        QTest::newRow("blank") << "blank";
    }

    void anUncleanFormatPreviewKeepsTheRawText() {
        QFETCH(QString, how);
        TakeHarness app;
        const QString id = unfinishedTake(app, false, "Try again");
        QJsonObject reply{{"formatted", how == "blank" ? "  " : "Polished"}};
        if (how != "no degraded")
            reply.insert("formatting_degraded", how == "degraded");
        if (how != "no suspect")
            reply.insert("output_suspect", how == "suspect");
        app.account.answers["v1/format-preview"] = {true, reply, QString()};
        QVERIFY(app.call(TakeCommand::Retry, id));
        QTRY_COMPARE(app.phase(), "idle");
        QCOMPARE(app.notices.shown, "Kivi couldn't safely finish this take. Raw text kept in Kivi.");
        QCOMPARE(app.row(id).value("status").toString(), "rawOnly");
        QCOMPARE(app.row(id).value("raw_text").toString(), "try again");
        QCOMPARE(app.row(id).value("formatted_text").toString(), "");
        QVERIFY(app.controller->retryableTakes().contains(id));
        QVERIFY(app.desktop.deliveries.isEmpty());
    }

    void theNextRetryRunsAfterTheFirstFails_data() {
        QTest::addColumn<QString>("how");
        QTest::newRow("token refused") << "token";
        QTest::newRow("session failed") << "session";
    }

    void theNextRetryRunsAfterTheFirstFails() {
        QFETCH(QString, how);
        TakeHarness app;
        const QString older = unfinishedTake(app, true, "Older");
        const QString newer = unfinishedTake(app, true, "Newer");
        const int before = app.sessionCount();
        if (how == "token") {
            app.account.bearers.hold = true;
            app.account.bearerError = "Your session expired";
        }
        QVERIFY(app.call(TakeCommand::RetryAll));
        if (how == "token") {
            app.account.bearerError.clear();
            app.account.bearers.release();
        } else {
            QVERIFY(app.untilConnecting());
            QCOMPARE(app.session()->config.takeId, newer);
            app.session()->fail("ERROR", "No");
        }
        QVERIFY(app.untilConnecting());
        QCOMPARE(app.session()->config.takeId, older);
        QCOMPARE(app.sessionCount(), before + (how == "token" ? 1 : 2));
        QVERIFY(app.recordings.contains(newer));
        QVERIFY(app.recordings.contains(older));
    }

    void startWaitsForTheFocusedWindow() {
        TakeHarness app;
        app.desktop.windows.hold = true;
        app.account.bearers.hold = true;
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.phase(), "connecting");
        app.account.bearers.release();
        QCOMPARE(app.sessionCount(), 0);
        app.desktop.windows.release();
        QCOMPARE(app.sessionCount(), 1);
        QVERIFY(app.session()->started);
    }

    void aTakeKeepsTheSettingsItStartedWith() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.languageHint = "hi-IN";
            all.stylePreset = "casual";
            all.inputDevice = "usb-mic";
            all.voiceSendEnabled = true;
            all.voiceSendTrigger = "send";
            all.voiceSendPressEnter = true;
            all.autoPaste = true;
        });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.edit([](Settings &all) {
            all.languageHint = "en-US";
            all.stylePreset = "formal";
            all.inputDevice = "built-in";
            all.voiceSendTrigger = "ship";
            all.voiceSendPressEnter = false;
        });
        QCOMPARE(app.session()->config.languageHint, "hi-IN");
        QCOMPARE(app.session()->config.stylePreset, "casual");
        QCOMPARE(app.session()->config.inputDevice, "usb-mic");
        emit app.session()->partial("hello send");
        QCOMPARE(app.phase(), "finishing");
        const QString id = app.session()->id;
        app.session()->answer("Hello, send.");
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Hello");
        QVERIFY(app.desktop.deliveries.first().pressReturn);
        QCOMPARE(app.row(id).value("language_hint").toString(), "hi-IN");
        QCOMPARE(app.row(id).value("style_preset").toString(), "casual");
    }

    void turningVoiceSendOffDuringATakeStopsIt() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
        });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.edit([](Settings &all) { all.voiceSendEnabled = false; });
        emit app.session()->partial("hello send");
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::Stop));
        app.session()->answer("Hello, send");
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Hello, send");
        QVERIFY(!app.desktop.deliveries.first().pressReturn);
    }

    void autoPasteTurnedOffDuringATakeIsWhatIsDelivered() {
        TakeHarness app;
        app.edit([](Settings &all) { all.autoPaste = true; });
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.edit([](Settings &all) { all.autoPaste = false; });
        QVERIFY(app.call(TakeCommand::Stop));
        app.session()->answer("Hello");
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QVERIFY(!app.desktop.deliveries.first().autoPaste);
    }

    void theSessionEndingTheAudioMovesToFinishing_data() {
        QTest::addColumn<bool>("retry");
        QTest::addColumn<bool>("listening");
        QTest::newRow("dictation, connecting") << false << false;
        QTest::newRow("dictation, listening") << false << true;
        QTest::newRow("retry, connecting") << true << false;
        QTest::newRow("retry, listening") << true << true;
    }

    void theSessionEndingTheAudioMovesToFinishing() {
        QFETCH(bool, retry);
        QFETCH(bool, listening);
        TakeHarness app;
        if (retry) {
            const QString id = unfinishedTake(app, true);
            QVERIFY(retryUntil(app, id, listening ? Stage::Listening : Stage::Connecting));
        } else {
            QVERIFY(app.call(TakeCommand::Start));
            QVERIFY(app.untilConnecting());
            if (listening)
                emit app.session()->listening();
        }
        QCOMPARE(app.phase(), listening ? "listening" : "connecting");
        app.cues.clear();
        emit app.session()->finishing();
        QCOMPARE(app.phase(), "finishing");
        if (retry)
            QVERIFY(app.cues.isEmpty());
        else
            QCOMPARE(app.cues, QList{Cue::Stop});
    }

    void signOutStopsADictationWithNothingSaved() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        const QString id = app.session()->id;
        const int running = app.sessionCount() - 1;
        app.controller->signedOut();
        QCOMPARE(app.cancelReason(running), "sign_out");
        QCOMPARE(app.phase(), "idle");
        QVERIFY(app.rows().isEmpty());
        QVERIFY(!app.recordings.contains(id));
        QCOMPARE(app.state().lastText, "");
    }

    void signOutDropsAWaitingRetry() {
        TakeHarness app;
        const QString first = unfinishedTake(app, true, "First");
        const QString second = unfinishedTake(app, true, "Second");
        QVERIFY(retryUntil(app, first, Stage::Listening));
        QVERIFY(app.call(TakeCommand::Retry, second));
        QVERIFY(app.state().retrying);
        const int sessions = app.sessionCount();
        app.controller->signedOut();
        QTest::qWait(20);
        QCOMPARE(app.phase(), "idle");
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.sessionCount(), sessions);
    }

    void retentionTurnedOffDropsWaitingRetries() {
        TakeHarness app;
        const QString running = unfinishedTake(app, true, "Running");
        const QString waiting = unfinishedTake(app, true, "Waiting");
        QVERIFY(retryUntil(app, running, Stage::Listening));
        QVERIFY(app.call(TakeCommand::Retry, waiting));
        QVERIFY(app.state().retrying);
        const int sessions = app.sessionCount();
        app.controller->recordingsDiscarded();
        QTest::qWait(20);
        QVERIFY(!app.state().retrying);
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.cancelReason(sessions - 1), "retention_off");
        QCOMPARE(app.sessionCount(), sessions);
    }

    void aRecordingEditGoesOnWhenRetentionIsTurnedOff() {
        TakeHarness app;
        app.account.answers["v1/edit"].json = {{"text", "Edited"}};
        QVERIFY(startEdit(app));
        app.controller->recordingsDiscarded();
        QCOMPARE(app.phase(), "listening");
        QVERIFY(app.call(TakeCommand::EditStop));
        app.session()->answer("Shorter");
        QTRY_COMPARE(app.state().lastText, "Edited");
    }

    void aFailedDictationPlaysNoCompleteCue() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        app.cues.clear();
        app.session()->fail("ERROR", "No");
        QVERIFY(app.cues.isEmpty());
    }

    void startWhileFinishingDoesNothing() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QVERIFY(app.call(TakeCommand::Stop));
        QCOMPARE(app.phase(), "finishing");
        const int sessions = app.sessionCount();
        app.cues.clear();
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.phase(), "finishing");
        QCOMPARE(app.sessionCount(), sessions);
        QVERIFY(app.cues.isEmpty());
        app.session()->answer("Done");
        QCOMPARE(app.state().lastText, "Done");
        QTest::qWait(20);
        QCOMPARE(app.phase(), "idle");
        QCOMPARE(app.sessionCount(), sessions);
    }

    void anEditIgnoresTheSendWord() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.autoPaste = true;
            all.voiceSendEnabled = true;
        });
        app.account.answers["v1/edit"].json = {{"text", "Edited"}};
        QVERIFY(startEdit(app));
        emit app.session()->partial("make it shorter send");
        QCOMPARE(app.phase(), "listening");
        QVERIFY(askForEdit(app, "Make it shorter, send"));
        QTRY_COMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Edited");
        QVERIFY(!app.desktop.deliveries.first().pressReturn);
    }

    void otherAudioIsLoweredOnlyWhileConnectingOrListening() {
        TakeHarness app;
        QVERIFY(app.call(TakeCommand::Start));
        QCOMPARE(app.phase(), "connecting");
        QVERIFY(app.ducked);
        QVERIFY(app.untilListening());
        QVERIFY(app.ducked);
        QVERIFY(app.call(TakeCommand::Stop));
        QCOMPARE(app.phase(), "finishing");
        QVERIFY(!app.ducked);
        app.session()->answer("Done");
        QCOMPARE(app.phase(), "idle");
        QVERIFY(!app.ducked);
    }

    void idleTimeoutAndUnverifiedFocusReachTheTake() {
        TakeHarness app;
        app.edit([](Settings &all) {
            all.idleTimeoutSecs = 90;
            all.voiceSendEnabled = true;
            all.autoPaste = true;
            all.voiceSendAllowUnverifiedFocus = true;
        });
        app.desktop.focus = Kivi::SensitiveFocus::Unknown;
        QVERIFY(app.call(TakeCommand::Start));
        QVERIFY(app.untilListening());
        QCOMPARE(app.session()->config.idleTimeoutSecs, 90);
        emit app.session()->partial("hello send");
        QCOMPARE(app.phase(), "finishing");
        app.session()->answer("Hello, send");
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QVERIFY(app.desktop.deliveries.first().allowUnverifiedFocus);
        QVERIFY(app.desktop.deliveries.first().pressReturn);
    }

    void autoPasteOffStillDelivers() {
        TakeHarness app;
        const QString id = app.dictate("Hello");
        QVERIFY(!id.isEmpty());
        QCOMPARE(app.desktop.deliveries.size(), 1);
        QCOMPARE(app.desktop.deliveries.first().text, "Hello");
        QVERIFY(!app.desktop.deliveries.first().autoPaste);
    }

    void anOlderUnfinishedTakeStaysRetryable() {
        TakeHarness app;
        const QString old = unfinishedTake(app, false, "Old words");
        QCOMPARE(app.row(old).value("duration_ms").toLongLong(), qint64(1500));
        for (int i = 0; i < 4; ++i)
            QVERIFY(!app.dictate(QStringLiteral("Done %1").arg(i)).isEmpty());
        QCOMPARE(app.controller->retryableTakes(), QSet<QString>{old});
    }
};

QTEST_GUILESS_MAIN(TakeControllerTests)
#include "take_controller_tests.moc"
