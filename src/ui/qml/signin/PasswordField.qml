import QtQuick
import QtQuick.Controls
import ".."
import "Corners.js" as Corners

Item {
    id: field

    property alias text: input.text
    property string placeholder: ""
    property string accessibleName: placeholder
    property string revealName: ""
    property bool revealed: false
    signal accepted()
    signal edited(string value)

    implicitHeight: 52
    implicitWidth: 280

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: theme.colors.surface2 || theme.background
        border.width: input.activeFocus ? 2 : 1
        border.color: input.activeFocus ? (theme.accent || theme.foreground) : (theme.colors.border1 || theme.foreground)

        Canvas {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            property color ink: theme.colors.inkSecondary || theme.foreground
            onInkChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Component.onCompleted: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.strokeStyle = ink
                ctx.lineWidth = 1.2
                ctx.strokeRect(3, 8, 12, 8)
                ctx.beginPath()
                ctx.arc(9, 8, 4, Math.PI, 0)
                ctx.stroke()
            }
        }

        TextInput {
            id: input
            anchors.left: parent.left
            anchors.right: reveal.left
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 44
            rightPadding: 8
            color: theme.foreground
            font.pixelSize: 16
            font.family: theme.readingFont
            echoMode: field.revealed ? TextInput.Normal : TextInput.Password
            passwordCharacter: "•"
            selectByMouse: true
            clip: true
            Accessible.name: field.accessibleName
            onTextEdited: field.edited(text)
            onAccepted: field.accepted()
        }

        Text {
            anchors.left: input.left
            anchors.leftMargin: input.leftPadding
            anchors.verticalCenter: parent.verticalCenter
            text: field.placeholder
            color: theme.colors.inkSecondary || theme.foreground
            font: input.font
            visible: input.text === "" && !input.activeFocus
        }

        ToolButton {
            id: reveal
            objectName: field.revealName
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 32
            height: 32
            visible: field.text !== ""
            focusPolicy: Qt.NoFocus
            Accessible.name: field.revealed ? qsTr("Hide password") : qsTr("Show password")
            onClicked: field.revealed = !field.revealed

            HintTip {
                visible: reveal.hovered
                text: reveal.Accessible.name
                cornerRadius: Corners.hint
            }

            contentItem: Text {
                text: field.revealed ? qsTr("Hide") : qsTr("Show")
                color: theme.colors.inkSecondary || theme.foreground
                font.pixelSize: 11
                font.family: theme.readingFont
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle { color: "transparent" }
        }
    }
}
