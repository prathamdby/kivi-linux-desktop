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
