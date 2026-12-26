import QtQuick

// Small keycap used where the interface explains a real shortcut.
Rectangle {
    id: root

    property string label: ""
    implicitWidth: Math.max(24, keyLabel.implicitWidth + 14)
    implicitHeight: 24
    color: theme.colors.surface2 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
    radius: Math.min(6, theme.radius)

    Text {
        id: keyLabel
        anchors.centerIn: parent
        text: root.label
        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
        font.family: theme.displayFont
        font.pixelSize: 11
        font.weight: Font.Medium
    }
}
