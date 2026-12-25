.pragma library

var Tabs = ["dictate", "edit", "hey"];

var Phases = {
    start: "start",
    caret: "caret",
    select: "select",
    listen: "listen",
    listenSelection: "listenSelection",
    morph: "morph",
    type: "type",
    done: "done"
};

var Beats = {
    dictate: [
        { at: 500, phase: "listen", step: 0, keysDown: true },
        { at: 2600, phase: "type", step: 1, keysDown: false },
        { at: 3400, phase: "done", step: 2, keysDown: null }
    ],
    edit: [
        { at: 500, phase: "select", step: 0, keysDown: null },
        { at: 1500, phase: "listenSelection", step: 1, keysDown: true },
        { at: 1800, phase: null, step: null, keysDown: false },
        { at: 1900, phase: null, step: 2, keysDown: null },
        { at: 3700, phase: "morph", step: 3, keysDown: true },
        { at: 3900, phase: null, step: null, keysDown: false },
        { at: 4700, phase: "done", step: 4, keysDown: null }
    ],
    hey: [
        { at: 500, phase: "caret", step: 0, keysDown: null },
        { at: 1500, phase: "listen", step: 1, keysDown: true },
        { at: 1800, phase: null, step: null, keysDown: false },
        { at: 1900, phase: null, step: 2, keysDown: null },
        { at: 4100, phase: "type", step: 3, keysDown: true },
        { at: 4300, phase: null, step: null, keysDown: false },
        { at: 5200, phase: "done", step: 4, keysDown: null }
    ]
};

function copyBeat(beat) {
    return {
        at: beat.at,
        phase: beat.phase === undefined ? null : beat.phase,
        step: beat.step === undefined ? null : beat.step,
        keysDown: beat.keysDown === undefined ? null : beat.keysDown
    };
}

function beats(tab) {
    var list = Beats[tab] || Beats.dictate;
    var copy = [];
    for (var i = 0; i < list.length; ++i)
        copy.push(copyBeat(list[i]));
    return copy;
}

function startFrame() {
    return { phase: "start", step: -1, keysDown: false };
}

function finishedFrame() {
    return { phase: "done", step: 99, keysDown: false };
}

function applyBeat(frame, beat) {
    return {
        phase: beat.phase !== null && beat.phase !== undefined ? beat.phase : frame.phase,
        step: beat.step !== null && beat.step !== undefined ? beat.step : frame.step,
        keysDown: beat.keysDown !== null && beat.keysDown !== undefined ? beat.keysDown : frame.keysDown
    };
}

function at(tab, elapsedMs) {
    var frame = startFrame();
    var list = Beats[tab] || Beats.dictate;
    for (var i = 0; i < list.length; ++i) {
        if (list[i].at <= elapsedMs)
            frame = applyBeat(frame, list[i]);
    }
    return frame;
}

function caretShown(frame) {
    return frame.phase === "start" || frame.phase === "caret" || frame.phase === "listen";
}

function selected(frame) {
    return frame.phase === "select" || frame.phase === "listenSelection";
}

function newShown(frame) {
    return frame.phase === "morph" || frame.phase === "type" || frame.phase === "done";
}

function newTextFadeDelay(shown, phase) {
    return shown && phase !== "done" ? 130 : 0;
}

function listening(frame) {
    return frame.phase === "listen" || frame.phase === "listenSelection";
}

function washed(frame) {
    return frame.phase === "morph" || frame.phase === "type";
}
