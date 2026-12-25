import QtQuick
import "Chords.mjs" as Chords

// A chord drawn as keycaps, in the style of Keycap.qml at walkthrough sizes.
Row {
    id: chordKeys

    property string chord
    property bool large: false
    property bool active: false

    spacing: large ? 28 : 12
    Accessible.role: Accessible.StaticText
    Accessible.name: chord

    Repeater {
        model: Chords.keys(chordKeys.chord).reduce((parts, key) => parts.concat(parts.length ? ["+", key] : [key]), [])

        Rectangle {
            required property string modelData
            readonly property bool joiner: modelData === "+"

            width: joiner ? label.implicitWidth
                          : Math.max(chordKeys.large ? 150 : 52, label.implicitWidth + 28)
            height: chordKeys.large ? 150 : 48
            radius: Math.min(chordKeys.large ? 22 : 8, theme.radius + (chordKeys.large ? 12 : 4))
            color: joiner ? "transparent" : chordKeys.active ? theme.accent : theme.colors.surface2
            border.width: joiner ? 0 : 1
            border.color: theme.colors.border1

            Text {
                id: label
                anchors.centerIn: parent
                text: parent.modelData
                color: chordKeys.active && !parent.joiner ? theme.accentForeground : theme.foreground
                font.family: theme.displayFont
                font.pixelSize: chordKeys.large ? 36 : 17
            }
        }
    }
}
