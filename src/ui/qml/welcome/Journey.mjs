// The first-run walkthrough: its scenes, their order, and when each may be left.

export const SCENES = Object.freeze([
    "SignedIn", "Language", "Permissions", "Meet", "Helper", "Dictate", "Hold",
    "Overview", "Chord", "HeyKivi", "Pizza", "Role", "Styles", "Go", "MoreExamples",
]);

export const TIMINGS = Object.freeze({
    splash: 1600,
    skipReveal: 3000,
    micConnecting: 1000,
    micAllowed: 1620,
    send: 650,
    sendSlide: 520,
    finishHeadStart: 3000,
    escapeGrace: 30000,
    escapeConfirm: 8000,
    sceneFade: 300,
    dockDelay: 500,
    dockDuration: 700,
});

const AFTER = {
    SignedIn: "Language", Language: "Permissions", Permissions: "Meet", Meet: "Helper",
    Helper: "Dictate", Dictate: "Overview", Hold: "Go", Overview: "Chord", Chord: "HeyKivi",
    HeyKivi: "Role", Pizza: "Role", Role: "Styles", Styles: "Go", MoreExamples: "Go", Go: null,
};

const BEFORE = {
    Meet: "Language", Helper: "Meet", Dictate: "Helper", Hold: "Go", Overview: "Dictate",
    Chord: "Overview", HeyKivi: "Chord", Pizza: "HeyKivi", Role: "HeyKivi", Styles: "Role",
    Go: "Styles", MoreExamples: "Go",
};

// A focused window is enough only while the gate is off. With it on, the window
// must be visible and not minimized.
export function canReceiveLessonInput(gateOn, active, visible, minimized) {
    return gateOn ? !!visible && !minimized : !!active;
}

export const practices = scene => ["Dictate", "Hold", "HeyKivi", "Pizza"].includes(scene);
export const checksShortcut = scene => scene === "Meet" || scene === "Chord";
export const usesHeyKivi = scene => scene === "HeyKivi" || scene === "Pizza";
export const canSkip = scene =>
    ["Language", "Meet", "Dictate", "Hold", "Chord", "HeyKivi", "Role", "Styles"].includes(scene);

// null after the last scene. Without saved personas there is no styles page.
export function forward(scene, stylesAvailable) {
    const next = AFTER[scene];
    return next === "Styles" && !stylesAvailable ? "Go" : next;
}

export function back(scene, stylesAvailable) {
    const previous = BEFORE[scene] || scene;
    return previous === "Styles" && !stylesAvailable ? "HeyKivi" : previous;
}

// Where the lessons start, given the scene saved by an unfinished run.
export function lessonEntry(saved) {
    const resumed = saved === "Hold" || saved === "MoreExamples" ? "Go"
                  : saved === "Pizza" ? "Role" : saved;
    const index = SCENES.indexOf(resumed);
    return index >= SCENES.indexOf("Meet") && index <= SCENES.indexOf("Go") ? resumed : "Meet";
}

export function canContinue(scene, state) {
    if (state.pressed || state.recording || state.saving || state.finishing)
        return false;
    if (checksShortcut(scene) && !state.verified)
        return false;
    return !practices(scene) || state.completed;
}

export function completedTake(scene, take) {
    if (!practices(scene) || take.phase !== "settled" || take.clarification)
        return false;
    if (usesHeyKivi(scene) ? !take.authored : !take.ratable)
        return false;
    return take.text.trim().length > 0;
}

// The "← Back" and "Skip for now" links of a scene. The microphone page adds
// its own Skip once its check has had time to finish.
export function links(scene) {
    return {
        back: !["SignedIn", "Language", "Permissions", "Meet", "Role", "Styles"].includes(scene),
        skip: canSkip(scene) && scene !== "Role" && scene !== "Styles",
    };
}
