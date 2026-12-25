import QtQuick
import "StyleData.mjs" as Data

// One example message, dressed as the kind of app it would be sent from.
Rectangle {
    id: preview

    property string group
    property string example
    property string firstName: "there"

    readonly property bool developer: group === "Developer"
    readonly property bool work: group === "Work Messaging"
    readonly property bool personal: group === "Personal Messaging"
    readonly property bool email: group === "Email"
    readonly property string author: firstName === "there" ? "You" : firstName

    function html(text) {
        return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;");
    }
    readonly property string body: Data.styledText(Data.spokenName(example, firstName), String(theme.accent))

    width: 292
    height: 236
    radius: Math.min(14, theme.radius + 6)
    color: theme.colors.surface2
    border.width: 1
    border.color: theme.colors.border1
    clip: true

    component Body: Text {
        objectName: "styleExample"
        textFormat: Text.StyledText
        text: preview.body
        color: theme.foreground
        font.pixelSize: preview.developer || preview.email ? 13 : 14
        wrapMode: Text.Wrap
    }

    Column {
        width: parent.width

        Text {
            visible: !preview.developer && !preview.personal
            x: 14
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: preview.work ? "# launch-review" : preview.email ? "New Message" : "Today at 9:41 AM"
            color: preview.work || preview.email ? theme.foreground : theme.colors.muted
            font.pixelSize: preview.work ? 13 : preview.email ? 12 : 11
            font.weight: preview.work || preview.email ? Font.DemiBold : Font.Normal
        }
        Column {
            visible: preview.personal
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: 6
            spacing: 3

            Avatar {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "Maya"
                implicitWidth: 26
                implicitHeight: 26
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Maya"
                color: theme.foreground
                font.pixelSize: 10
            }
        }
        Repeater {
            model: preview.email ? [["To:", "Maya"], ["Subject:", "Launch review"]] : []

            Item {
                required property var modelData
                width: preview.width
                height: 26

                Rectangle {
                    width: parent.width
                    height: 1
                    color: theme.colors.border1
                }
                Text {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.StyledText
                    text: "<font color=\"" + theme.colors.muted + "\">" + parent.modelData[0] + "</font> "
                          + parent.modelData[1]
                    color: theme.foreground
                    font.pixelSize: 12
                }
            }
        }
        Rectangle {
            visible: !preview.developer
            width: parent.width
            height: 1
            color: theme.colors.border1
        }
    }

    Column {
        y: preview.developer ? 14 : preview.work ? 46 : preview.personal ? 62 : preview.email ? 94 : 46
        x: 14
        width: parent.width - 28
        spacing: 8

        Rectangle {
            visible: preview.personal
            width: incoming.implicitWidth + 24
            height: incoming.implicitHeight + 14
            radius: Math.min(16, theme.radius + 10)
            color: theme.colors.surface1

            Text {
                id: incoming
                anchors.centerIn: parent
                text: "dinner at 8 tonight?"
                color: theme.foreground
                font.pixelSize: 14
            }
        }
        Rectangle {
            visible: preview.personal
            anchors.right: parent.right
            width: 236
            height: outgoing.implicitHeight + 14
            radius: Math.min(16, theme.radius + 10)
            color: theme.colors.accentWash

            Body {
                id: outgoing
                x: 12
                y: 7
                width: parent.width - 24
            }
        }
        Row {
            visible: preview.work
            width: parent.width
            spacing: 10

            Avatar {
                name: preview.author
                implicitWidth: 30
                implicitHeight: 30
                radius: Math.min(7, theme.radius + 2)
            }
            Column {
                width: parent.width - 40
                spacing: 3

                Text {
                    objectName: "styleAuthor"
                    textFormat: Text.StyledText
                    text: "<b>" + preview.html(preview.author) + "</b>  <font color=\"" + theme.colors.muted + "\">9:41 AM</font>"
                    color: theme.foreground
                    font.pixelSize: 13
                }
                Body { width: parent.width }
            }
        }
        Body {
            visible: !preview.work && !preview.personal
            width: parent.width
        }
    }

    Row {
        visible: preview.developer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 14

        Text {
            width: parent.width - 24
            anchors.verticalCenter: parent.verticalCenter
            text: "Agent  ⌄"
            color: theme.colors.muted
            font.pixelSize: 11
            font.weight: Font.Medium
        }
        Rectangle {
            width: 24
            height: 24
            radius: 12
            color: theme.foreground

            Text {
                anchors.centerIn: parent
                text: "↑"
                color: theme.background
                font.pixelSize: 15
            }
        }
    }
}
