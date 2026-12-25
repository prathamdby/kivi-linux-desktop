import QtQuick
import "Corners.js" as Corners

Item {
    id: box

    property string text: ""
    readonly property int cells: 6
    signal edited(string value)

    implicitWidth: cells * 48 + (cells - 1) * 12
    implicitHeight: 58

    function clear() {
        text = ""
        input.text = ""
    }

    function focusEntry() {
        input.forceActiveFocus()
    }

    function sanitize(raw) {
        let out = ""
        let count = 0
        for (const ch of raw) {
            if (!/\p{N}/u.test(ch))
                continue
            out += ch
            count += 1
            if (count === box.cells)
                break
        }
        return out
    }

    Row {
        spacing: 12
        Repeater {
            model: box.cells
            Rectangle {
                width: 48
                height: 58
                radius: Corners.otpCell
                color: theme.colors.surface1 || theme.background
                border.width: input.activeFocus && index === Math.min(box.text.length, box.cells - 1) ? 2 : 1
                border.color: border.width === 2 ? (theme.accent || theme.foreground) : (theme.colors.border1 || theme.foreground)
                Text {
                    anchors.centerIn: parent
                    text: box.text.charAt(index)
                    color: theme.foreground
                    font.pixelSize: 21
                    font.family: theme.readingFont
                    font.weight: Font.Medium
                }
            }
        }
    }

    TextInput {
        id: input
        objectName: "codeInput"
        anchors.fill: parent
        color: "transparent"
        selectionColor: "transparent"
        selectedTextColor: "transparent"
        font.pixelSize: 21
        maximumLength: 24
        inputMethodHints: Qt.ImhDigitsOnly
        Accessible.name: qsTr("6-digit code")
        onTextEdited: {
            const clean = box.sanitize(text)
            if (clean !== text)
                text = clean
            if (box.text !== text) {
                box.text = text
                box.edited(text)
            }
        }
    }
}
