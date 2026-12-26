import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Popup {
    id: help
    objectName: "help"
    required property var shell

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    background: Rectangle {
        color: theme.colors.surface1 || theme.background
        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
        border.width: 1
        radius: Math.min(14, theme.radius)
    }

    ColumnLayout {
        spacing: 12
        implicitWidth: Math.min(420, shell.width - 96)
        LayoutMirroring.enabled: shell.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Shortcuts")
            font.pixelSize: 20
            font.family: theme.displayFont
        }

        Repeater {
            model: [
                { keys: "Space", action: qsTr("Start or stop dictation") },
                { keys: "1-8", action: qsTr("Record, history, settings, shortcuts, dictionary, memory, styles, clipboard") },
                { keys: "Esc", action: qsTr("Cancel dictation") },
                { keys: "Alt+Space", action: qsTr("Toggle dictation in any app") },
                { keys: "Right Alt", action: qsTr("Hold to talk in any app") },
                { keys: "Super+Alt+E", action: qsTr("Edit selected text with Hey Kivi") },
                { keys: "?", action: qsTr("Show or hide the shortcuts") },
                { keys: "Q", action: qsTr("Quit") }
            ]
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 16

                Item {
                    Layout.preferredWidth: 132
                    implicitHeight: 24

                    Keycap {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        label: modelData.keys
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: modelData.action
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
            }
        }
    }
}
