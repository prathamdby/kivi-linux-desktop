import QtQuick
import "Journey.mjs" as Journey
import "LessonCopy.mjs" as Copy

// Meet, Helper, Dictate, Hold, Chord, Hey Kivi, Pizza and Go.
Item {
    id: lesson

    property string scene
    property PracticeSession practice: PracticeSession {}
    property string talkKey: "Right Alt"
    property string heyKiviKey: "Super + Alt + E"
    property string firstName: "there"
    property bool finishing: false
    property bool captureAvailable: false
    property bool reducedMotion: false

    property bool docked: false
    property real dock: 0

    readonly property bool check: Journey.checksShortcut(scene)
    readonly property bool go: scene === "Go"
    readonly property real desktopY: scene === "Dictate" ? 184 : scene === "Hold" ? 164 : scene === "Helper" ? 168 : 160
    readonly property var view: Copy.lessonView({
        scene: scene, talk: talkKey, edit: heyKiviKey, firstName: firstName, finishing: finishing, docked: docked,
        pressed: practice.pressed, holding: practice.holding, verified: practice.verified,
        completed: practice.completed, listening: practice.listening, processing: practice.processing,
        escapePending: practice.escapePending, notice: practice.notice,
    })

    signal next()
    signal cancelRequested()
    signal openOptional(string scene)
    signal changeKey()
    signal answerChanged(string text)
    signal answerSubmitted()

    width: 1180
    height: 760

    Component.onCompleted: {
        if (scene !== "Helper")
            return;
        if (reducedMotion) {
            docked = true;
            dock = 1;
        } else {
            dockDelay.start();
        }
    }

    Timer {
        id: dockDelay
        interval: Journey.TIMINGS.dockDelay
        onTriggered: {
            lesson.docked = true;
            dockMove.start();
        }
    }

    NumberAnimation {
        id: dockMove
        target: lesson
        property: "dock"
        to: 1
        duration: Journey.TIMINGS.dockDuration
        easing.type: Easing.InOutCubic
    }

    StageText {
        id: heading
        objectName: "lessonHeading"
        x: 120
        y: lesson.view.headingTop
        width: 940
        heading: true
        font.pixelSize: 40
        text: lesson.view.heading
    }

    StageText {
        objectName: "lessonSubtitle"
        x: 150
        y: heading.y + Math.max(52, heading.height) + 8
        width: 880
        color: theme.colors.muted
        text: lesson.view.subtitle
    }

    Item {
        visible: lesson.check

        ChordKeys {
            objectName: "lessonKeys"
            x: 590 - width / 2
            y: 310
            large: true
            active: lesson.practice.pressed || lesson.practice.verified
            chord: lesson.scene === "Chord" ? lesson.heyKiviKey : lesson.talkKey
        }
        Text {
            objectName: "lessonVerified"
            visible: lesson.practice.verified
            x: 579
            y: 524
            text: "✓"
            color: theme.accent
            font.pixelSize: 28
            font.weight: Font.Bold
        }
        TextLink {
            objectName: "lessonChangeKey"
            visible: lesson.captureAvailable
            x: 430
            y: 594
            width: 320
            accent: true
            text: "Use a different key"
            onClicked: if (!lesson.practice.pressed) lesson.changeKey()
        }
        StageText {
            objectName: "lessonKeyNote"
            visible: !lesson.captureAvailable
            x: 250
            y: 602
            width: 680
            color: theme.colors.muted
            font.pixelSize: 14
            text: "To use a different key, change it in your desktop’s keyboard settings."
        }
    }

    Item {
        visible: lesson.go

        Bird {
            x: 485
            y: 298
            width: 210
            height: 230
        }
        TextLink {
            objectName: "lessonMoreExamples"
            x: 430
            y: 586
            width: 320
            accent: true
            text: "More Hey Kivi examples"
            onClicked: lesson.openOptional("MoreExamples")
        }
        TextLink {
            objectName: "lessonTryHold"
            x: 965
            y: 700
            width: 180
            text: "Try hold-to-talk"
            onClicked: lesson.openOptional("Hold")
        }
    }

    Rectangle {
        id: desktop
        objectName: "lessonDesktop"
        visible: !lesson.check && !lesson.go && opacity > 0
        opacity: lesson.scene === "Helper" ? lesson.dock : 1
        x: 70
        y: lesson.desktopY
        width: 1040
        height: 483
        radius: Math.min(16, theme.radius + 8)
        color: theme.colors.surface1
        border.width: 1
        border.color: theme.colors.border1
        clip: true

        Loader {
            active: !lesson.check && !lesson.go && lesson.scene !== "Helper"
            x: Journey.usesHeyKivi(lesson.scene) ? 32 : 154
            y: 24
            sourceComponent: PracticeApp {
                scene: lesson.scene
                firstName: lesson.firstName
                practice: lesson.practice
                view: lesson.view
                reducedMotion: lesson.reducedMotion
                onAnswerChanged: text => lesson.answerChanged(text)
                onAnswerSubmitted: lesson.answerSubmitted()
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 28
            color: theme.colors.surface2

            Row {
                anchors.centerIn: parent
                spacing: 12
                Repeater {
                    model: 5
                    Rectangle {
                        width: 16
                        height: 16
                        radius: 4
                        color: theme.colors.border1
                    }
                }
            }
            Text {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: "9:41"
                color: theme.colors.muted
                font.pixelSize: 11
            }
        }
    }

    PracticeOrb {
        id: orb
        objectName: "lessonOrb"
        readonly property real restingCentre: lesson.desktopY + 451 - height / 2
        visible: !lesson.check && !lesson.go
        x: 590 - width / 2
        y: (lesson.scene === "Helper" ? 380 + (restingCentre - 380) * lesson.dock : restingCentre) - height / 2
        listening: lesson.practice.listening
        processing: lesson.practice.processing
    }

    Bird {
        visible: Journey.practices(lesson.scene) && lesson.practice.completed
        x: 81
        y: 668
        width: 48
        height: 56
    }

    ActionButton {
        objectName: "lessonNext"
        visible: lesson.view.showNext
        enabled: lesson.view.nextEnabled
        x: 480
        y: lesson.check ? 654 : lesson.go ? 652 : 676
        text: lesson.view.nextLabel
        onClicked: lesson.next()
    }

    Item {
        x: 330
        y: 676
        width: 520
        height: 52

        Row {
            anchors.centerIn: parent
            spacing: 12

            Row {
                objectName: "lessonFooter"
                visible: lesson.view.showFooter && !lesson.practice.processing
                spacing: 12
                anchors.verticalCenter: parent.verticalCenter

                ChordKeys {
                    anchors.verticalCenter: parent.verticalCenter
                    chord: lesson.view.footerKey
                    active: lesson.practice.listening
                }
                Text {
                    objectName: "lessonFooterText"
                    anchors.verticalCenter: parent.verticalCenter
                    text: lesson.view.footerText
                    color: theme.foreground
                    font.pixelSize: 17
                }
            }
            TextLink {
                objectName: "lessonCancel"
                visible: lesson.view.showCancel
                anchors.verticalCenter: parent.verticalCenter
                text: "Cancel"
                onClicked: lesson.cancelRequested()
            }
        }
    }
}
