import QtQuick
import QtQuick.Controls
import ".."
import "Corners.js" as Corners

Button {
    id: control

    property string hint: ""
    property string description: ""
    property bool primary: false
    property real cornerRadius: Corners.control

    implicitHeight: 26
    hoverEnabled: true
    leftInset: 0
    rightInset: 0
    topInset: 0
    bottomInset: 0
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    focusPolicy: Qt.NoFocus
    Accessible.name: control.hint || control.text
    Accessible.description: control.description
    HintTip {
        visible: control.hovered && control.hint !== ""
        text: control.hint
        cornerRadius: Corners.control
    }

    background: Rectangle {
        radius: control.cornerRadius
        color: control.primary ? (theme.colors.accentWash || theme.colors.surface2)
                               : control.hovered ? (theme.colors.surface2 || theme.background) : "transparent"
        border.width: control.primary ? 1 : 0
        border.color: theme.colors.border2 || theme.colors.border1 || theme.accent
    }

    contentItem: Label {
        text: control.text
        font.pixelSize: 12
        font.weight: Font.Medium
        color: control.primary ? (theme.colors.accentText || theme.accent)
                               : (theme.colors.inkSecondary || theme.foreground)
        opacity: control.enabled ? 1 : 0.5
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
