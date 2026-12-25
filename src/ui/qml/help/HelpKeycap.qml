import QtQuick

// Keycap used in the how-to demo, steps and tips. Compact keycaps sit inline
// with text; the full size one has the raised key ledge from the help demo.
Item {
    id: root

    property string label: ""
    property bool pressed: false
    property bool compact: false

    implicitWidth: Math.max(compact ? 22 : 28, labelText.implicitWidth + (compact ? 10 : 12))
    implicitHeight: compact ? 19 : 28

    Rectangle {
        id: ledge
        visible: !root.compact
        x: 0
        y: 2
        width: root.width
        height: root.compact ? 17 : 26
        radius: Math.min(6, theme.radius)
        color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
        opacity: root.pressed ? 0 : 1
    }

    Rectangle {
        id: face
        x: 0
        y: root.compact ? 0 : (root.pressed ? 2 : 0)
        width: root.width
        height: root.compact ? 19 : 26
        radius: Math.min(6, theme.radius)
        color: root.pressed
               ? (theme.colors.sideRowSelected || theme.colors.selection)
               : (theme.colors.surface2 || theme.background)
        border.width: 1
        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

        Text {
            id: labelText
            anchors.centerIn: parent
            text: root.label
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.family: theme.displayFont
            font.pixelSize: root.compact ? 10 : 12
            font.weight: Font.Medium
        }
    }

    Accessible.ignored: true
}
