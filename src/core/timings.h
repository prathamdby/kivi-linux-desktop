#pragma once

namespace Kivi {

// Every wait, retry, backoff and timeout, in milliseconds.
struct Timings {
    struct {
        int connect = 12000;
        int ack = 4000;
        int ready = 15000;
        int ping = 20000;
        int pong = 8000;
        int final = 120000;
        int formatMin = 30000;
        int formatSlack = 15000;
        int formatMax = 180000;
        int reconnect[6] = {50, 250, 500, 1000, 1500, 2000};
        int lateFinalWindow = 600000;
        int lateFinalPoll = 1000;
        int lateFinalPollMin = 500;
        int lateFinalPollMax = 5000;
        int authRefresh = 720000;
        int authAck = 4000;
    } dictation;
    struct {
        int request = 15000;
        int landingProbe = 3000;
        int mintRetryFirst = 300;
        int mintRetrySecond = 700;
        int googleSignIn = 600000;
        int usageRetry = 1500;
    } account;
    struct {
        int request = 60000;
        int step = 120000;
        int chained = 180000;
        int googleRetry = 5000;
        int resend = 30000;
        int resendTick = 250;
    } signUp;
    struct {
        int ownerProbe = 150;
        int startProbe = 200;
        int startWait = 4000;
        int startPoll = 40;
        int startPollProbe = 100;
        int connect = 600;
        int reply = 3000;
        int replySlice = 50;
        int windowReconnect = 1000;
        int serviceRestart = 4000;
        int serviceRestartLongestFactor = 15;
        int replaceSettle = 2250; // idle this long before an older service is replaced
    } ipc;
    struct {
        int clipboardCapture = 1500;
        int silentStop = 500;
        int dictationReply = 2500;
        int editReply = 6000;
        int statusReply = 2500;
        int previewFirstKey = 800;
        int previewKeyGap = 300;
        int previewShot = 1500;
        int focusedScreen = 200;
        int pillLock = 1500;
        int pillLockTry = 100;
        int pillLockPause = 30;
        int pillLockStale = 10000;
        int pillGiveUp = 5000;
    } app;
    struct {
        int reload = 80;
        int rounding = 500;
        int roundingProcessExit = 1000;
        int themeReconnect = 1000;
        int themeReconnectMax = 60000;
        int pillDoubleClick = 400;
        int pillDoubleClickFloor = 200;
        int pillDockReturn = 200;
        int pillMotionFrame = 16;
    } ui;
    struct {
        int busCall = 400;
        int busSlowCall = 500;
        int command = 900;
        int commandStart = 400;
        int commandKill = 250;
        int filterStart = 1000;
        int filterSettle = 1500;
        int filterPoll = 25;
        int filterStop = 500;
        int filterBackoff = 2000;
        int filterBackoffMax = 30000;
        int playbackPoll = 800;
        int captureFormat = 2000; // for parec to say how many channels it sends
        int captureStop = 500;
        int captureKill = 200;
    } audio;
    struct {
        int secretStart = 800;
        int secretTool = 1500;
        // How often a keyring that failed is asked whether it is open again.
        int keyringRecheck = 60000;
        int databaseBusy = 2000;
    } store;
    struct {
        int clipboardWatcherStop = 200;
        int clipboardWatcherKill = 100;
        int ownClipboardWrite = 3000;
        int probeCommand = 900;
        int listCommand = 1200;
        int shortCommand = 600;
        int commandKill = 100;
        int monitors = 700;
        int paste = 250;
        int pasteSettle = 300;
        int pasteSettleMax = 2000;
        int copySelection = 450;
        int copySelectionPoll = 40;
        int screenContext = 1800;
        int selectedText = 1500;
        int editSelectedText = 1200;
        int sensitiveFocus = 300;
        int accessibilityAddress = 500;
        int accessibilityAddressDuringProbe = 200;
        int accessibilityCall = 1000;
        int accessibilityCallMin = 20;
        int accessibilityCallSlack = 30; // a blocking bus call returns a little after its timeout
        int accessibilityPeer = 200;
        int activeWindow = 300;
        int requestLimit = 15000; // the command-line previews give up after this
        int loopSlice = 10;
        int readersQuiet = 60;     // no request for this long: clipboard watchers have read
        int readersMax = 400;
        int keyRelease = 2000;     // how long held keys may delay the paste shortcut
        int shortcutHeld = 600000; // a delivery stays queued while Kivi's own shortcut is held
        int modifierRelease = 250; // after a shortcut's release, for its other keys to come up
        int pasteConfirm = 2500;   // how long the app has to ask for the text
        int shortcutRepeatGap = 30; // shorter than the first repeat of a held key
        int shortcutLostRelease = 1000;
        int portalReply = 3000;
        int portalReplySlack = 500;
        int portalStep = 5000;
        int portalDialog = 60000; // how long the person has to answer
        int portalIdle = 15000;
        int portalSilentStart = 500; // a session that takes longer waited in the dialog
        int portalFocusSettle = 250; // for focus to return after the dialog, before typing
        int portalOwner = 150; // the clipboard's owner is reported shortly after a session starts
        int clipboardRead = 1000;
        int clipboardSave = 2000; // formats not read by then are left out of what is put back
        int clipboardTransfer = 5000; // a reader that takes the clipboard slower than this failed
        int wlList = 700;
        int wlRead = 900;
        int wlWrite = 1200;
        int wlPoll = 40;
        int wlStop = 200;
        int wtypeCommand = 1200;
        int compositorQuery = 900;
        int gnomeReply = 300;
        int kwinReply = 500;
        int kwinReport = 2000;
        int x11StalledTransfer = 5000; // a transfer the requestor stops reading is dropped
        int pasteRestoreDelay = 600;   // after the paste shortcut, before the old clipboard returns
        int lateCopyWindow = 1000;     // an app that copies this long after the probe gave up is undone
        int x11RemapSettle = 30;       // for apps to read a keymap changed for one key
        int clipboardCapture = 2000;   // a clipboard capture command running longer is ended
        int shortcutApproval = 30 * 60 * 1000; // a shortcut dialog left open this long is still the person's
    } desktop;
    struct {
        int holdToSubmit = 420;
        int editHint = 500;
        int editorWarmUp = 200;
        int ready = 4000;
        int request = 20000;
        int undoLinger = 5000;
        int readBack[4] = {120, 100, 200, 300};
        int undoReadBack[5] = {80, 160, 280, 480, 800};
        int selectionSpent = 1000;
    } heyKivi;
};

inline constexpr Timings kTimings{};

} // namespace Kivi
