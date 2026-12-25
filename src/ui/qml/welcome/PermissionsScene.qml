import QtQuick
import "Journey.mjs" as Journey

// "Let Kivi hear you." The host runs the microphone check and reports it.
Item {
    id: scene

    property string status: "checking" // checking, allowed, noDevice, busy or failed
    property string hint // "", "muted" or "zeroVolume": allowed, but it would hear nothing
    property var devices: [] // [{id, name, isDefault}]
    property string device // chosen id, "" for the system default
    property bool reducedMotion: false
    property bool devicesOpen: false

    property string shownStatus: "checking" // the last result, "checking" until there is one
    property string shownHint // its hint, empty unless allowed
    property bool running: true // a check is in progress
    property bool waiting: false // allowed, and holding for Continue
    property bool connected: false
    property bool slow: false

    readonly property bool allowed: shownStatus === "allowed"
    readonly property bool checking: shownStatus === "checking"
    readonly property bool problem: !allowed && !checking
    readonly property bool skipVisible: problem || (checking && slow)
    readonly property bool pickerVisible: devices.length > 0 && (allowed ? connected && shownHint.length > 0 : problem)
    readonly property var options: {
        const system = devices.find(entry => entry.isDefault);
        return [{ id: "", name: system ? "System default (" + system.name + ")" : "System default" }].concat(devices);
    }
    readonly property string copy: {
        switch (shownStatus) {
        case "allowed": return "Microphone access is on.\nLet’s set up typing next.";
        case "noDevice": return "Kivi can’t find a microphone.\nConnect one, then check again.";
        case "busy": return "Another app is using your microphone.\nClose its recording, then check again.";
        case "failed": return pickerVisible
            ? "Kivi couldn’t start your microphone.\nChoose another one below, or check it in Sound settings."
            : "Kivi couldn’t start your microphone.\nCheck it in Sound settings, then check again.";
        default: return "Checking your microphone.\nLet’s set up typing next.";
        }
    }
    readonly property bool soundLink: shownStatus === "failed" || (allowed && connected && waiting)

    signal next()
    signal checkRequested()
    signal deviceChosen(string id)
    signal soundSettingsRequested()

    width: 1180
    height: 760

    onPickerVisibleChanged: if (!pickerVisible) devicesOpen = false

    // A check after a problem keeps the card. Any other check starts over.
    function follow() {
        running = status === "checking";
        connect.stop();
        advance.stop();
        slowTimer.stop();
        if (running && problem)
            return;
        shownStatus = status;
        shownHint = status === "allowed" ? hint : "";
        if (!running && status !== "allowed")
            waiting = false;
        connected = false;
        slow = false;
        if (running)
            slowTimer.restart();
        else if (status === "allowed" && reducedMotion)
            settle();
        else if (status === "allowed")
            connect.restart();
    }

    // Allowed and working goes on by itself; a warning waits for Continue.
    function settle() {
        connected = true;
        if (shownHint)
            waiting = true;
        if (waiting)
            return;
        advance.interval = reducedMotion ? 0 : Journey.TIMINGS.micAllowed;
        advance.restart();
    }

    onStatusChanged: follow()
    onHintChanged: {
        if (running || !allowed)
            return;
        shownHint = hint;
        if (hint && connected) {
            waiting = true;
            advance.stop();
        }
    }
    Component.onCompleted: {
        follow();
        checkRequested();
    }

    Timer {
        id: slowTimer
        interval: Journey.TIMINGS.skipReveal
        onTriggered: scene.slow = true
    }
    Timer {
        id: connect
        interval: Journey.TIMINGS.micConnecting
        onTriggered: scene.settle()
    }
    Timer {
        id: advance
        onTriggered: scene.next()
    }

    MouseArea {
        anchors.fill: parent
        visible: scene.devicesOpen
        onClicked: scene.devicesOpen = false
    }

    Rectangle {
        x: 290
        y: 380 - height / 2
        width: 600
        height: content.height + 64
        radius: Math.min(12, theme.radius + 4)
        color: theme.colors.surface2
        border.width: 1
        border.color: theme.colors.border1

        Column {
            id: content
            y: 32
            width: parent.width
            spacing: 18

            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 240
                height: 140

                Rectangle {
                    x: 30
                    y: 8
                    width: 56
                    height: 90
                    radius: 28
                    color: scene.allowed ? theme.accent : theme.colors.muted
                }
                Rectangle {
                    x: 55
                    y: 104
                    width: 6
                    height: 28
                    color: theme.colors.border2
                }
                Rectangle {
                    x: 28
                    y: 130
                    width: 60
                    height: 8
                    radius: 4
                    color: theme.colors.border2
                }
                Bird {
                    x: 118
                    y: 16
                    width: 108
                    height: 124
                }
            }
            StageText {
                objectName: "permissionsHeading"
                width: parent.width
                heading: true
                text: "Let Kivi hear you."
            }
            StageText {
                objectName: "permissionsCopy"
                x: 30
                width: parent.width - 60
                color: theme.colors.muted
                text: scene.copy
            }
            StageText {
                objectName: "permissionsStatus"
                visible: scene.checking || scene.allowed
                width: parent.width
                color: theme.accent
                font.pixelSize: 16
                text: scene.connected ? "✓ Microphone allowed" : "Connecting…"
            }
            StageText {
                objectName: "permissionsHint"
                visible: scene.connected && scene.shownHint.length > 0
                x: 40
                width: parent.width - 80
                color: theme.colors.orange
                font.pixelSize: 15
                text: scene.shownHint === "muted"
                      ? "Your microphone is muted, so Kivi would hear silence."
                      : "Your microphone’s volume is at 0, so Kivi would hear silence."
            }
            Item {
                visible: scene.pickerVisible
                width: parent.width
                height: 96
                z: scene.devicesOpen ? 1 : 0

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Microphone"
                    color: theme.colors.muted
                    font.pixelSize: 16
                }
                LanguagePicker {
                    y: 28
                    anchors.horizontalCenter: parent.horizontalCenter
                    enabled: !scene.running
                    controlName: "permissionsDevices"
                    entries: scene.options
                    value: scene.device
                    open: scene.devicesOpen
                    searchHint: "Search microphones"
                    emptyLabel: "No microphones found."
                    fieldAccessibleName: "Microphone"
                    onToggled: scene.devicesOpen = !scene.devicesOpen
                    onDismissed: scene.devicesOpen = false
                    onChosen: id => {
                        scene.devicesOpen = false;
                        scene.deviceChosen(id);
                    }
                }
            }
            ActionButton {
                objectName: "permissionsAction"
                visible: !scene.running && (scene.problem || (scene.connected && scene.waiting))
                anchors.horizontalCenter: parent.horizontalCenter
                width: 280
                text: scene.allowed ? "Continue" : "Check again"
                onClicked: scene.allowed ? scene.next() : scene.checkRequested()
            }
            StageText {
                objectName: "permissionsRecheck"
                visible: scene.running && scene.problem
                width: parent.width
                color: theme.accent
                font.pixelSize: 16
                text: "Connecting…"
            }
            TextLink {
                objectName: "permissionsSound"
                visible: scene.soundLink
                enabled: !scene.running
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Open Sound settings"
                onClicked: scene.soundSettingsRequested()
            }
        }
    }
}
