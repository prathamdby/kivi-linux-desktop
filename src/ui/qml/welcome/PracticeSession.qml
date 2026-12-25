import QtQuick
import "Journey.mjs" as Journey

// One lesson's practice. The host reports the take from the real dictation or
// Hey Kivi pipeline through the properties, feeds the global shortcuts in
// through press() and release(), and acts on the signals.
QtObject {
    id: session

    property string scene
    property bool canReceiveInput: true
    property bool paused: false

    property string phase: "idle" // idle, listening, processing or settled
    property string text
    property bool ratable: false
    property bool authored: false
    property var clarification: null // {question, draft, actionEnabled} while Kivi asks
    property bool holding: false // the talk key is held past a tap
    property string hint // why the last attempt produced nothing

    readonly property bool listening: phase === "listening"
    readonly property bool processing: phase === "processing"
    property bool pressed: false
    property bool verified: false
    property bool completed: false
    property bool escapePending: false
    property string notice
    property string banner

    property bool armed: false
    property double listeningSince: 0
    property string previousPhase: "idle"

    signal talkEdge(bool down)
    signal editEdge(bool down)
    signal cancelled()
    signal answerEdited(string text)
    signal answerSubmitted()

    function enter(next) {
        const takeActive = pressed || listening || processing;
        scene = next;
        phase = previousPhase = "idle";
        text = hint = notice = banner = "";
        ratable = authored = holding = false;
        clarification = null;
        pressed = verified = completed = armed = escapePending = false;
        if (takeActive)
            cancelled();
    }

    function press(role) { edge(role, true); }
    function release(role) { edge(role, false); }

    function edge(role, down) {
        if (paused)
            return;
        if (!canReceiveInput) {
            if (!down)
                cancel();
            return;
        }
        if (Journey.checksShortcut(scene)) {
            if (role !== (scene === "Chord" ? "edit" : "talk"))
                return;
            // Verified by a whole press and release made on this page.
            if (!down && armed)
                verified = true;
            pressed = armed = down;
            return;
        }
        if (!Journey.practices(scene) || (role === "edit") !== Journey.usesHeyKivi(scene))
            return;
        pressed = down;
        if (role === "edit")
            editEdge(down);
        else
            talkEdge(down);
    }

    function cancel() {
        pressed = armed = escapePending = false;
        cancelled();
    }

    // A take past half a minute needs a second Escape before it is thrown away.
    function pressEscape() {
        if (!pressed && !listening)
            return false;
        if (listening && !escapePending && Date.now() - listeningSince > Journey.TIMINGS.escapeGrace) {
            escapePending = true;
            confirmation.restart();
        } else {
            cancel();
        }
        return true;
    }

    // These read phase itself: the listening and processing bindings may not
    // have caught up when a change handler runs.
    function judge() {
        if (phase === "listening")
            completed = false;
        else if (Journey.completedTake(scene, session))
            completed = true;
    }

    onPhaseChanged: {
        judge();
        const wasActive = previousPhase === "listening" || previousPhase === "processing";
        previousPhase = phase;
        if (phase === "listening")
            listeningSince = Date.now();
        else
            escapePending = false;
        if (completed || phase === "listening" || phase === "processing")
            notice = "";
        else if (wasActive && Journey.practices(scene) && hint.trim())
            notice = hint;
    }
    onTextChanged: judge()
    onRatableChanged: judge()
    onAuthoredChanged: judge()
    onClarificationChanged: judge()
    onPausedChanged: if (paused) cancel()
    onCanReceiveInputChanged: if (!canReceiveInput && (pressed || listening || processing)) cancel()

    property Timer confirmation: Timer {
        interval: Journey.TIMINGS.escapeConfirm
        onTriggered: session.escapePending = false
    }
}
