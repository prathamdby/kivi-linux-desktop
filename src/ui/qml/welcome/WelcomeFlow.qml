import QtQuick
import "Chords.mjs" as Chords
import "Journey.mjs" as Journey
import "Progress.mjs" as Progress

// The first-run walkthrough, from "You’re in." to "You’re ready to go.". It
// starts when created; the host sets the account, desktop and device
// properties, stores what storeRequested() asks, and closes it on finished().
Item {
    id: flow

    property var settings: ({}) // the stored values under Progress.KEYS
    property string userId
    property string orgId
    property string workspaceId
    property string displayName
    property bool replay: false
    property bool reducedMotion: false

    property string desktop // "kde", "gnome", "hyprland", "sway" or "x11"
    property string talkKey: Chords.defaultTalk(desktop)
    property string heyKiviKey: Chords.defaultHeyKivi(desktop)
    property bool captureAvailable: false // the host can bind a recorded shortcut

    property var globalRomanize: null
    property string micStatus: "checking"
    property string micHint
    property var micDevices: []
    property string micDevice

    property bool stylesAvailable: true
    property var styleGroups: ({})
    property bool stylesLoading: false
    property int pendingStyleSaves: 0

    readonly property alias practice: session
    readonly property alias page: loader.item

    property string scene
    property string screen
    property bool finishing: false
    property bool stylesSaving: false

    readonly property string firstName: displayName.trim().split(/\s+/)[0] || "there"
    readonly property string account: Progress.accountKey(userId)
    readonly property bool navigable: !finishing && !stylesSaving && !session.pressed && !session.listening
    readonly property var links: Journey.links(scene)

    signal storeRequested(var patch)
    signal languageChosen(var choice)
    signal micCheckRequested()
    signal micDeviceChosen(string id)
    signal soundSettingsRequested()
    signal keyChosen(string role, string chord) // role is "talk" or "edit"
    signal sceneEntered(string scene)
    signal stylesSaveRequested(var choices)
    signal stylesRetryRequested()
    signal finished(var hotkeys) // {talk, heyKivi}

    function store(patch) {
        settings = Progress.apply(settings, patch);
        storeRequested(patch);
    }

    function show(name, component) {
        loader.sourceComponent = null;
        scene = name;
        screen = component;
        loader.sourceComponent = pages[component];
    }

    function start() {
        if (replay) {
            show("", "greeting");
        } else if (Progress.savedScene(settings, account)) {
            session.enter("Permissions");
            show("Permissions", "permissions");
        } else {
            splash();
        }
    }

    function splash() {
        show("SignedIn", "signedIn");
        splashTimer.start();
    }

    function language(revisit) {
        if (!revisit && !replay && Progress.languageDone(settings, account)) {
            session.enter("Permissions");
            show("Permissions", "permissions");
        } else {
            session.enter("Language");
            show("Language", "language");
        }
    }

    function leaveLanguage(choice) {
        if (choice) {
            store(Progress.saveLanguages(choice.primary, choice.secondary));
            const owner = Progress.owner(userId, orgId, workspaceId);
            if (choice.romanize !== null && owner)
                store(Progress.queueScript(owner, choice.romanize));
            languageChosen(choice);
        }
        if (!replay)
            store(Progress.saveLanguageDone(settings, account));
        session.enter("Permissions");
        show("Permissions", "permissions");
    }

    function startLessons() {
        go(Progress.savedScene(settings, account) && !replay
           ? Journey.lessonEntry(Progress.savedScene(settings, account)) : "Meet");
    }

    function go(name) {
        if (name === "Styles" && !stylesAvailable)
            name = "Go";
        session.enter(name);
        if (!replay)
            store(Progress.saveScene(settings, account, name));
        show(name, name === "Role" ? "role" : name === "Styles" ? "styles"
                   : name === "Overview" || name === "MoreExamples" ? "examples" : "lesson");
        sceneEntered(name);
    }

    // Continue, and with skipping set, "Skip for now".
    function forward(skipping) {
        const state = {
            pressed: session.pressed, recording: session.listening, saving: stylesSaving,
            finishing: finishing, verified: session.verified, completed: session.completed,
        };
        if (finishing || (!skipping && !Journey.canContinue(scene, state)))
            return;
        const next = Journey.forward(scene, stylesAvailable);
        if (next)
            go(next);
        else
            finishUp();
    }

    function back() {
        if (!navigable)
            return;
        const previous = Journey.back(scene, stylesAvailable);
        if (previous === "Language")
            language(true);
        else
            go(previous);
    }

    function skip() {
        if (!navigable)
            return;
        if (screen === "language") {
            leaveLanguage(null);
        } else if (screen === "permissions") {
            startLessons();
        } else {
            session.cancel();
            forward(true);
        }
    }

    // Pending style saves get a short head start before the window closes.
    function finishUp() {
        finishing = true;
        if (!replay)
            store(Progress.clearScene());
        if (pendingStyleSaves > 0) {
            headStart.start();
            stylesRetryRequested();
        } else {
            complete();
        }
    }

    function complete() {
        headStart.stop();
        screen = "done";
        if (!replay)
            store(Progress.markOnboarded(settings, account));
        finished({ talk: talkKey, heyKivi: heyKiviKey });
    }

    function pickKey() {
        if (!navigable)
            return;
        session.paused = true;
        show(scene, "keys");
    }

    onPendingStyleSavesChanged: if (pendingStyleSaves === 0 && headStart.running) complete()

    implicitWidth: 1180
    implicitHeight: 760
    focus: true
    Component.onCompleted: start()

    Keys.onEscapePressed: event => event.accepted = session.pressEscape()

    PracticeSession {
        id: session
        canReceiveInput: Journey.canReceiveLessonInput(true, flow.Window.active,
                                                      flow.Window.window && flow.Window.window.visible,
                                                      flow.Window.visibility === Window.Minimized)
    }

    Timer {
        id: splashTimer
        interval: Journey.TIMINGS.splash
        onTriggered: flow.language(false)
    }

    Timer {
        id: headStart
        interval: Journey.TIMINGS.finishHeadStart
        onTriggered: flow.complete()
    }

    readonly property var pages: ({
        greeting: greetingPage, signedIn: signedInPage, language: languagePage, permissions: permissionsPage,
        lesson: lessonPage, examples: examplesPage, role: rolePage, styles: stylesPage, keys: keysPage,
    })

    Backdrop { anchors.fill: parent }

    Item {
        id: stage
        width: 1180
        height: 760
        anchors.centerIn: parent
        scale: Math.min(flow.width / width, flow.height / height)

        Loader {
            id: loader
            onLoaded: {
                // Keys reach the page, and Escape bubbles up from it to the flow.
                item.forceActiveFocus();
                if (!flow.reducedMotion)
                    fade.restart();
            }
        }

        NumberAnimation {
            id: fade
            target: loader
            property: "opacity"
            from: 0
            to: 1
            duration: Journey.TIMINGS.sceneFade
        }

        TextLink {
            objectName: "stageBack"
            Accessible.name: "← Back"
            visible: flow.links.back && flow.screen !== "keys" && flow.screen !== "done"
            enabled: flow.navigable
            x: 0
            y: 700
            width: 100
            text: "← Back"
            onClicked: flow.back()
        }
        TextLink {
            objectName: "stageSkip"
            Accessible.name: "Skip for now"
            visible: flow.screen === "permissions" ? !!(loader.item && loader.item.skipVisible)
                     : flow.links.skip && flow.screen !== "keys" && flow.screen !== "done"
            enabled: flow.navigable
            x: 1020
            y: 700
            width: 140
            text: "Skip for now"
            onClicked: flow.skip()
        }
    }

    Component {
        id: greetingPage
        GreetingScene {
            reducedMotion: flow.reducedMotion
            onBegin: flow.splash()
        }
    }
    Component {
        id: signedInPage
        SignedInScene {}
    }
    Component {
        id: languagePage
        LanguageScene {
            settings: flow.settings
            owner: Progress.owner(flow.userId, flow.orgId, flow.workspaceId)
            globalRomanize: flow.globalRomanize
            onNext: choice => flow.leaveLanguage(choice)
        }
    }
    Component {
        id: permissionsPage
        PermissionsScene {
            status: flow.micStatus
            hint: flow.micHint
            devices: flow.micDevices
            device: flow.micDevice
            reducedMotion: flow.reducedMotion
            onCheckRequested: flow.micCheckRequested()
            onDeviceChosen: id => flow.micDeviceChosen(id)
            onSoundSettingsRequested: flow.soundSettingsRequested()
            onNext: flow.startLessons()
        }
    }
    Component {
        id: lessonPage
        LessonScene {
            scene: flow.scene
            practice: session
            talkKey: flow.talkKey
            heyKiviKey: flow.heyKiviKey
            firstName: flow.firstName
            finishing: flow.finishing
            captureAvailable: flow.captureAvailable
            reducedMotion: flow.reducedMotion
            onNext: flow.forward(false)
            onCancelRequested: session.cancel()
            onOpenOptional: name => { if (flow.navigable) flow.go(name); }
            onChangeKey: flow.pickKey()
            onAnswerChanged: text => session.answerEdited(text)
            onAnswerSubmitted: session.answerSubmitted()
        }
    }
    Component {
        id: examplesPage
        ExamplesScene {
            more: flow.scene === "MoreExamples"
            firstName: flow.firstName
            shortcut: flow.heyKiviKey
            reducedMotion: flow.reducedMotion
            onNext: flow.forward(false)
        }
    }
    Component {
        id: rolePage
        RoleScene {
            selection: Progress.roles(flow.settings, flow.userId)
            navigable: flow.navigable
            onBackRequested: flow.back()
            onSkipRequested: flow.skip()
            onNext: chosen => {
                flow.store(Progress.saveRoles(flow.settings, flow.userId, chosen));
                flow.forward(false);
            }
        }
    }
    Component {
        id: stylesPage
        StylesScene {
            id: styles
            groups: flow.styleGroups
            loading: flow.stylesLoading
            firstName: flow.firstName
            navigable: flow.navigable
            onBackRequested: flow.back()
            onSkipRequested: flow.skip()
            onSavingChanged: flow.stylesSaving = saving
            onNext: flow.forward(false)
            onSaveRequested: choices => {
                const owner = Progress.owner(flow.userId, flow.orgId, flow.workspaceId);
                if (owner)
                    flow.store(Progress.queueStyles(flow.settings, owner, choices));
                flow.stylesSaveRequested(choices);
            }
        }
    }
    Component {
        id: keysPage
        KeyPickerScene {
            heyKivi: flow.scene === "Chord"
            chord: heyKivi ? flow.heyKiviKey : flow.talkKey
            other: heyKivi ? flow.talkKey : flow.heyKiviKey
            desktop: flow.desktop
            onChosen: next => {
                if (heyKivi)
                    flow.heyKiviKey = next;
                else
                    flow.talkKey = next;
                flow.keyChosen(heyKivi ? "edit" : "talk", next);
            }
            onDone: {
                session.paused = false;
                flow.go(flow.scene);
            }
        }
    }
}
