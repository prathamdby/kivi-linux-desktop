import QtQuick

// Lays out mixed bold text, word chunks and inline keycaps with wrapping.
Flow {
    id: root

    property var tokens: []
    property int fontSize: 13
    spacing: 0

    Repeater {
        model: root.tokens

        delegate: Item {
            id: token
            required property var modelData
            readonly property bool isKey: modelData.kind === "key"

            implicitWidth: isKey ? keycap.implicitWidth : label.implicitWidth
            implicitHeight: isKey ? 19 : label.implicitHeight
            Accessible.ignored: true

            Text {
                id: label
                visible: !token.isKey
                text: token.isKey ? "" : token.modelData.text
                color: token.modelData.bold
                       ? theme.foreground
                       : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                font.pixelSize: root.fontSize
                font.weight: token.modelData.bold ? Font.DemiBold : Font.Normal
            }

            HelpKeycap {
                id: keycap
                visible: token.isKey
                compact: true
                label: token.isKey ? token.modelData.label : ""
            }
        }
    }
}
