import QtQuick
import QtQuick.Controls

Button {
    id: control

    property bool primary: false
    property bool destructive: false

    implicitHeight: 32
    implicitWidth: Math.max(34, implicitContentWidth + leftPadding + rightPadding)
    topInset: 0
    bottomInset: 0
    leftPadding: 14
    rightPadding: 14
    topPadding: 0
    bottomPadding: 0
    font.pixelSize: 13
    focusPolicy: Qt.StrongFocus

    background: Rectangle {
        radius: Math.min(8, theme.radius)
        color: control.primary ? (control.down ? Qt.darker(theme.accent, 1.15) : theme.accent)
                               : control.down || control.hovered ? theme.colors.selection : theme.colors.surface1
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? theme.accent
                      : control.destructive ? theme.colors.danger
                      : control.primary ? theme.accent : theme.colors.border1
    }

    contentItem: Label {
        text: control.text
        font: control.font
        color: control.primary ? theme.accentForeground
               : control.destructive ? theme.colors.danger : theme.foreground
        opacity: control.enabled ? 1 : 0.5
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
