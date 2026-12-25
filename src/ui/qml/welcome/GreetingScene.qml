import QtQuick
import "Motion.mjs" as Motion

// "Hi, welcome to Kivi!", shown when the walkthrough is replayed.
FocusScope {
    id: scene

    property bool reducedMotion: false
    property real elapsed: 0
    readonly property var frame: Motion.greeting(reducedMotion ? Motion.GREETING_SECONDS : elapsed)

    signal begin()

    width: 1180
    height: 760
    Component.onCompleted: {
        if (!reducedMotion)
            play.start();
    }

    function proceed() {
        if (frame.ready)
            begin();
    }

    Keys.onReturnPressed: proceed()
    Keys.onEnterPressed: proceed()

    NumberAnimation {
        id: play
        target: scene
        property: "elapsed"
        to: Motion.GREETING_SECONDS
        duration: Motion.GREETING_SECONDS * 1000
    }

    StageText {
        objectName: "greetingHello"
        x: 190
        y: 343 + scene.frame.helloY
        width: 800
        heading: true
        font.pixelSize: 56
        opacity: scene.frame.helloOpacity
        text: "Hi, welcome to Kivi!"
    }
    Column {
        x: 200
        y: 242 + scene.frame.thoughtsY
        width: 780
        opacity: scene.frame.thoughtsOpacity

        StageText {
            width: parent.width
            heading: true
            font.pixelSize: 56
            text: "Where your thoughts"
        }
        StageText {
            objectName: "greetingSecondLine"
            width: parent.width
            heading: true
            font.pixelSize: 56
            text: scene.frame.secondLine
        }
    }
    StageText {
        x: 290
        y: 392 + scene.frame.everywhereY
        width: 600
        heading: true
        font.pixelSize: 56
        color: theme.accent
        opacity: scene.frame.everywhereOpacity
        text: "everywhere."
    }
    Bird {
        x: 66
        y: 512 + scene.frame.y
        width: 200
        height: 228
        rotation: scene.frame.rotation
        transform: Scale {
            origin.x: 100
            origin.y: 114
            xScale: scene.frame.scaleX
            yScale: scene.frame.scaleY
        }
    }
    Column {
        x: 468
        y: 500 + scene.frame.buttonY
        width: 244
        spacing: 22
        opacity: scene.frame.buttonOpacity

        ActionButton {
            objectName: "greetingBegin"
            anchors.horizontalCenter: parent.horizontalCenter
            enabled: scene.frame.ready
            text: "Let’s begin"
            onClicked: scene.begin()
        }
        StageText {
            width: parent.width
            color: theme.colors.muted
            font.pixelSize: 12
            text: "Press Enter to continue"
        }
    }
}
