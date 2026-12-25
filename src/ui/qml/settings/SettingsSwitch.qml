import QtQuick
import QtQuick.Controls

// A switch that never flips itself: it asks, and shows what `on` says.
AbstractButton {
    id: control

    property bool on: false
    signal requested(bool on)

    implicitWidth: 32
    implicitHeight: 18
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: control.requested(!control.on)
    Accessible.onToggleAction: control.requested(!control.on)
    onClicked: control.requested(!control.on)

    background: Rectangle {
        radius: height / 2
        color: control.on ? theme.accent : theme.colors.border2
        border.width: control.visualFocus ? 2 : 0
        border.color: theme.foreground

        Rectangle {
            width: 14
            height: 14
            radius: 7
            y: 2
            x: control.on ? parent.width - width - 2 : 2
            color: control.on ? theme.accentForeground : theme.colors.surface2
        }
    }
}
