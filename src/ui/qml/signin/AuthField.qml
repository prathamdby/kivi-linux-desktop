import QtQuick
import "Corners.js" as Corners

Item {
    id: field

    property alias text: input.text
    property string placeholder: ""
    property string accessibleName: placeholder
    property string icon: "email"
    property int inputHints: Qt.ImhNone
    signal accepted()
    signal edited(string value)

    implicitHeight: 52
    implicitWidth: 280

    Rectangle {
        anchors.fill: parent
        radius: Corners.authField
        color: theme.colors.surface2 || theme.background
        border.width: input.activeFocus ? 2 : 1
        border.color: input.activeFocus ? (theme.accent || theme.foreground) : (theme.colors.border1 || theme.foreground)

        Item {
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            visible: field.icon !== ""

            Canvas {
                id: iconCanvas
                anchors.fill: parent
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
                    ctx.beginPath()
                    if (field.icon === "person") {
                        ctx.arc(9, 5, 3, 0, Math.PI * 2)
                        ctx.moveTo(1, 16)
                        ctx.bezierCurveTo(1, 9, 17, 9, 17, 16)
                    } else {
                        ctx.rect(1, 3, 16, 12)
                        ctx.moveTo(1, 3)
                        ctx.lineTo(9, 10)
                        ctx.lineTo(17, 3)
                    }
                    ctx.stroke()
                }
            }
        }

        TextInput {
            id: input
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: field.icon === "" ? 16 : 44
            rightPadding: 16
            color: theme.foreground
            font.pixelSize: 16
            font.family: theme.readingFont
            inputMethodHints: field.inputHints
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
    }
}
