import QtQuick
import QtQuick.Controls
import "Journey.mjs" as Journey
import "LessonCopy.mjs" as Copy

// The pretend app a lesson writes into: a chat for Dictate and Hold, a mail
// draft for Hey Kivi and a note for Pizza.
Rectangle {
    id: app

    property string scene
    property string firstName: "there"
    property var practice
    property var view
    property bool reducedMotion: false
    property bool sent: false

    readonly property bool mail: scene === "HeyKivi"
    readonly property bool note: scene === "Pizza"
    readonly property bool chat: scene === "Dictate" || scene === "Hold"
    readonly property bool completed: practice.completed
    readonly property bool busy: practice.listening || practice.processing

    signal answerChanged(string text)
    signal answerSubmitted()

    width: Journey.usesHeyKivi(scene) ? 976 : 732
    height: 400
    radius: Math.min(10, theme.radius + 4)
    color: theme.colors.surface2
    border.width: 1
    border.color: theme.colors.border1
    clip: true

    onCompletedChanged: {
        sent = false;
        if (completed && chat) {
            if (reducedMotion)
                sent = true;
            else
                sendTimer.restart();
        } else {
            sendTimer.stop();
        }
    }

    Timer {
        id: sendTimer
        interval: Journey.TIMINGS.send
        onTriggered: app.sent = true
    }

    Column {
        id: header
        width: parent.width

        Rectangle {
            width: parent.width
            height: app.scene === "Hold" || app.mail ? 40 : 54
            color: theme.colors.surface1

            Row {
                anchors.centerIn: parent
                spacing: 10

                Avatar {
                    visible: app.scene === "Dictate"
                    name: "Dinner"
                    implicitWidth: 30
                    implicitHeight: 30
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "practiceAppTitle"
                    text: Copy.appTitle(app.scene)
                    color: theme.foreground
                    font.pixelSize: 15
                    font.weight: Font.Medium
                }
            }
        }

        Repeater {
            model: app.mail ? [["To:", "Maya"], ["Subject:", "Design review"]] : []

            Row {
                required property var modelData
                x: 32
                height: 32

                Text {
                    width: 72
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.modelData[0]
                    color: theme.colors.muted
                    font.pixelSize: 16
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.modelData[1]
                    color: theme.foreground
                    font.pixelSize: 16
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: theme.colors.border1
        }
    }

    Flickable {
        id: scroll
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        contentHeight: content.height + (app.note ? 44 : 24)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        visible: !app.practice.clarification
        onContentHeightChanged: contentY = app.completed ? Math.max(0, contentHeight - height) : 0

        Column {
            id: content
            x: 32
            y: app.note ? 32 : 12
            width: parent.width - 64

            Column {
                visible: app.scene === "Dictate"
                height: 142
                spacing: 14

                Repeater {
                    model: [
                        { name: "Maya", text: "Let’s do dinner at my place tomorrow.", width: 420 },
                        { name: "Arjun", text: "Hey " + app.firstName + ", does seven work? Let us know if you can make it.",
                          width: 480 },
                    ]

                    Row {
                        required property var modelData
                        spacing: 8

                        Avatar {
                            anchors.bottom: parent.bottom
                            name: parent.modelData.name
                        }
                        Column {
                            spacing: 4

                            Text {
                                text: parent.parent.modelData.name
                                color: theme.colors.muted
                                font.pixelSize: 11
                            }
                            Rectangle {
                                width: parent.parent.modelData.width
                                height: message.implicitHeight + 16
                                radius: Math.min(18, theme.radius + 12)
                                color: theme.colors.surface1

                                Text {
                                    id: message
                                    x: 14
                                    y: 8
                                    width: parent.width - 28
                                    text: parent.parent.parent.modelData.text
                                    color: theme.foreground
                                    font.pixelSize: 15
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
            }

            Column {
                visible: app.scene === "Hold"
                width: parent.width
                spacing: 12

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8

                    Avatar { name: "Aditi" }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Aditi Shah"
                        color: theme.foreground
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 636
                    text: "Hey " + app.firstName + ", can you send the updated deck before lunch, with the "
                          + "onboarding screens and a quick summary?"
                    color: theme.foreground
                    font.pixelSize: 20
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }

            Text {
                visible: app.note
                height: implicitHeight + 16
                text: "Pizza night"
                color: theme.foreground
                font.pixelSize: 20
            }

            Column {
                visible: app.chat && app.sent
                objectName: "practiceSent"
                anchors.right: parent.right
                bottomPadding: 12
                spacing: 4
                opacity: visible ? 1 : 0
                Behavior on opacity {
                    enabled: !app.reducedMotion
                    NumberAnimation { duration: Journey.TIMINGS.sendSlide; easing.type: Easing.InOutCubic }
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    text: app.firstName === "there" ? "You" : app.firstName
                    color: theme.colors.muted
                    font.pixelSize: 12
                }
                Rectangle {
                    anchors.right: parent.right
                    width: Math.min(540, sentText.implicitWidth + 36)
                    height: sentText.height + 24
                    radius: Math.min(14, theme.radius + 8)
                    color: app.scene === "Hold" ? theme.accent : theme.colors.accentWash

                    Text {
                        id: sentText
                        x: 18
                        y: 12
                        width: parent.width - 36
                        text: app.practice.text
                        color: app.scene === "Hold" ? theme.accentForeground : theme.foreground
                        font.pixelSize: 15
                        wrapMode: Text.Wrap
                    }
                }
            }

            Item {
                width: 1
                height: app.sent ? 0 : app.mail ? 52 : app.chat ? 40 : 0
            }

            Row {
                width: parent.width
                spacing: 10

                Rectangle {
                    id: plus
                    visible: app.scene === "Dictate"
                    anchors.bottom: parent.bottom
                    width: 32
                    height: 32
                    radius: 16
                    color: theme.colors.surface1
                    opacity: app.completed ? 0 : 1

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: theme.foreground
                        font.pixelSize: 18
                    }
                }

                Rectangle {
                    objectName: "practiceComposer"
                    width: parent.width - (plus.visible ? plus.width + parent.spacing : 0)
                    height: Math.max(app.sent ? 52 : app.completed || app.note ? 0 : app.mail ? 156 : 98,
                                     field.implicitHeight + (app.note ? 0 : 28))
                    radius: app.scene === "Hold" ? Math.min(8, theme.radius + 2) : Math.min(14, theme.radius + 8)
                    color: "transparent"
                    border.width: app.note || (app.completed && !app.sent) ? 0 : 1
                    border.color: theme.colors.border1

                    Column {
                        id: field
                        x: app.note ? 0 : 18
                        y: app.note ? 0 : 14
                        width: parent.width - 2 * x
                        spacing: 8
                        visible: !app.sent

                        Text {
                            objectName: "practiceInvitation"
                            visible: !app.completed
                            text: app.view.invitation
                            color: theme.accent
                            font.pixelSize: 17
                        }
                        Item {
                            width: parent.width
                            height: Math.max(editor.visible ? editor.implicitHeight : 0,
                                             suggestion.visible ? suggestion.implicitHeight : 0)

                            // Holds the last finished sentence through a take that produces nothing.
                            TextEdit {
                                id: editor
                                objectName: "practiceEditor"
                                width: parent.width
                                readOnly: true
                                selectByMouse: true
                                visible: text.length > 0
                                opacity: app.busy ? 0 : 1
                                color: theme.foreground
                                font.pixelSize: app.mail || app.note ? 16 : 15
                                wrapMode: TextEdit.Wrap
                                Accessible.name: Copy.editorName(app.scene)

                                Binding on text {
                                    when: app.completed
                                    value: app.practice.text
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Text {
                                id: suggestion
                                objectName: "practiceSuggestion"
                                visible: !app.completed && (editor.text.length === 0 || app.busy)
                                width: parent.width
                                text: Copy.suggestion(app.scene)
                                color: theme.colors.muted
                                font.pixelSize: app.mail || app.note ? 16 : 15
                                wrapMode: Text.Wrap
                            }
                        }
                    }

                    Bird {
                        visible: !app.completed && !app.note
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        y: -58
                        width: 52
                        height: 60
                    }
                }
            }
        }
    }

    Column {
        objectName: "practiceClarification"
        visible: !!app.practice.clarification
        anchors.top: header.bottom
        anchors.topMargin: 32
        x: 32
        width: parent.width - 64
        spacing: 16

        Text {
            width: parent.width
            text: app.practice.clarification ? app.practice.clarification.question : ""
            color: theme.foreground
            font.pixelSize: 20
            wrapMode: Text.Wrap
        }
        TextField {
            id: answer
            objectName: "practiceAnswer"
            width: parent.width
            maximumLength: 20000
            enabled: !app.busy
            text: app.practice.clarification ? app.practice.clarification.draft : ""
            onTextEdited: app.answerChanged(text)
            onAccepted: if (proceed.enabled) app.answerSubmitted()
            Accessible.name: "Your answer"
        }
        ActionButton {
            id: proceed
            objectName: "practiceAnswerContinue"
            text: "Continue"
            enabled: !!app.practice.clarification && app.practice.clarification.actionEnabled
                     && answer.text.trim().length > 0
            onClicked: app.answerSubmitted()
        }
    }
}
