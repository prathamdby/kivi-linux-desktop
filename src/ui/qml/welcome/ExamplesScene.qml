import QtQuick
import QtQuick.Controls
import "ExampleData.mjs" as Data

// "Meet Hey Kivi" and the longer "More ways to use Hey Kivi".
Item {
    id: scene

    property bool more: false
    property string firstName: "there"
    property string shortcut
    property bool reducedMotion: false
    property int selected: 0

    // How far the replay has got: words spoken, then words written.
    property int spoken: 0
    property int written: 0

    readonly property var example: Data.EXAMPLES[selected]
    readonly property var requestWords: example.request.split(" ")
    readonly property var resultWords: Data.resultFor(selected, firstName).split(" ")
    readonly property bool finished: written >= resultWords.length

    signal next()

    width: 1180
    height: 760

    function replay() {
        spoken = reducedMotion ? requestWords.length : 1;
        written = reducedMotion ? resultWords.length : 0;
        if (!reducedMotion)
            reveal.restart();
    }

    function select(index) {
        selected = index;
        replay();
    }

    Component.onCompleted: replay()

    Timer {
        id: reveal
        repeat: true
        interval: scene.spoken < scene.requestWords.length ? 65 : scene.written === 0 ? 60 : 20
        onTriggered: {
            if (scene.spoken < scene.requestWords.length)
                scene.spoken += 1;
            else
                scene.written = Math.min(scene.resultWords.length, scene.written + 6);
            if (scene.finished)
                stop();
        }
    }

    StageText {
        objectName: "examplesHeading"
        x: scene.more ? 74 : 120
        y: scene.more ? 52 : 48
        width: scene.more ? 1032 : 940
        heading: true
        font.pixelSize: scene.more ? 44 : 40
        text: scene.more ? "More ways to use Hey Kivi." : "Meet Hey Kivi."
    }
    StageText {
        visible: !scene.more
        x: 150
        y: 108
        width: 880
        color: theme.colors.muted
        text: "Give Kivi the idea. It finds the words."
    }

    Rectangle {
        x: 160
        y: 154
        width: 860
        height: 452
        radius: Math.min(8, theme.radius + 4)
        color: theme.colors.surface2
        border.width: 1
        border.color: theme.colors.border1
        clip: true

        Rectangle {
            id: bar
            width: parent.width
            height: 40
            color: theme.colors.surface1

            Text {
                objectName: "examplesDestination"
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                text: scene.example.destination
                color: theme.foreground
                font.pixelSize: 13
            }
            TextLink {
                objectName: "examplesReplay"
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: "↻  Replay"
                onClicked: scene.replay()
            }
        }

        Column {
            id: said
            x: 56
            y: 48
            width: parent.width - 80
            spacing: 5

            Text {
                text: "You say"
                color: theme.colors.muted
                font.pixelSize: 12
            }
            Text {
                objectName: "examplesRequest"
                width: parent.width
                height: 48
                text: scene.requestWords.slice(0, scene.spoken).join(" ")
                color: theme.foreground
                font.pixelSize: 18
                wrapMode: Text.Wrap
            }
        }
        Text {
            x: 24
            y: 68
            text: "〰"
            color: theme.accent
            font.pixelSize: 20
        }
        Rectangle {
            y: 121
            width: parent.width
            height: 1
            color: theme.colors.border1
        }

        Flickable {
            y: 122
            width: parent.width
            height: parent.height - y
            contentHeight: output.height + 28
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Column {
                id: output
                x: 24
                y: 14
                width: parent.width - 48
                spacing: 14

                Column {
                    visible: !!scene.example.subject

                    Repeater {
                        model: scene.example.subject ? [["To:", "Maya"], ["Subject:", scene.example.subject]] : []

                        Row {
                            required property var modelData
                            height: 30

                            Text {
                                width: 76
                                text: parent.modelData[0]
                                color: theme.colors.muted
                                font.pixelSize: 16
                            }
                            Text {
                                text: parent.modelData[1]
                                color: theme.foreground
                                font.pixelSize: 16
                            }
                        }
                    }
                }
                Text {
                    visible: scene.selected === 1
                    text: "Trip planning"
                    color: theme.foreground
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }
                Row {
                    visible: scene.selected === 2
                    spacing: 10

                    Avatar {
                        name: "Maya"
                        implicitWidth: 30
                        implicitHeight: 30
                    }
                    Rectangle {
                        width: question.implicitWidth + 24
                        height: question.implicitHeight + 24
                        radius: Math.min(14, theme.radius + 8)
                        color: theme.colors.surface1

                        Text {
                            id: question
                            anchors.centerIn: parent
                            text: "We’re at the restaurant. Are you on your way?"
                            color: theme.foreground
                            font.pixelSize: 15
                        }
                    }
                }
                Text {
                    objectName: "examplesResult"
                    width: parent.width
                    textFormat: Text.StyledText
                    text: Data.body(scene.selected, scene.firstName,
                                    scene.finished ? undefined : scene.resultWords.slice(0, scene.written).join(" "))
                    color: theme.foreground
                    font.pixelSize: 16
                    wrapMode: Text.Wrap
                }
                Text {
                    objectName: "examplesNote"
                    visible: text.length > 0
                    width: parent.width
                    text: Data.note(scene.selected, scene.shortcut)
                    color: theme.colors.muted
                    font.pixelSize: 16
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 620
        spacing: 20

        Repeater {
            model: 3

            TextLink {
                required property int index
                objectName: "examplesTab" + index
                height: 42
                text: Data.EXAMPLES[index].title
                accent: scene.selected === index
                onClicked: scene.select(index)

                Rectangle {
                    visible: parent.accent
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width - 28
                    height: 2
                    color: theme.accent
                }
            }
        }
        TextLink {
            id: moreButton
            objectName: "examplesMore"
            visible: scene.more
            height: 42
            accent: scene.selected > 2
            text: (scene.selected > 2 ? scene.example.title : "More") + "  ▾"
            onClicked: menu.open()

            Menu {
                id: menu
                objectName: "examplesMenu"
                y: moreButton.height

                Repeater {
                    model: Data.EXAMPLES.length - 3

                    MenuItem {
                        required property int index
                        text: Data.EXAMPLES[index + 3].title
                        onTriggered: scene.select(index + 3)
                    }
                }
            }
        }
    }

    ActionButton {
        objectName: "examplesNext"
        x: 480
        y: scene.more ? 684 : 676
        text: scene.more ? "Back to Kivi" : "Try Hey Kivi"
        onClicked: scene.next()
    }
}
