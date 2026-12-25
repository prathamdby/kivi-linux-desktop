import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shared dialog card for the how-to guide and the shortcut sheet. Children
// declared on an instance are placed in the card's column below the header.
Item {
    id: root

    property string title: ""
    property string subtitle: ""
    property string dialogId: ""
    property real cardWidth: 640
    signal closeRequested()
    default property alias content: cardColumn.data

    implicitWidth: cardWidth
    implicitHeight: card.height

    Rectangle {
        id: card
        objectName: root.dialogId
        width: root.cardWidth
        height: cardColumn.implicitHeight + 15 + 19
        radius: Math.min(16, theme.radius)
        color: theme.colors.surface1 || theme.background
        border.width: 1
        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
        Accessible.role: Accessible.Dialog
        Accessible.name: root.title

        ColumnLayout {
            id: cardColumn
            x: 19
            y: 15
            width: parent.width - 38
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 14
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: root.title
                        color: theme.foreground
                        font.family: theme.displayFont
                        font.pixelSize: 20
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                        Accessible.name: root.title
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: root.subtitle !== ""
                        text: root.subtitle
                        color: theme.colors.inkSecondary || theme.colors.muted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }

                AbstractButton {
                    id: closeButton
                    objectName: "Dialog.Close"
                    implicitWidth: 28
                    implicitHeight: 28
                    Layout.alignment: Qt.AlignTop | Qt.AlignRight
                    Layout.topMargin: -4
                    Layout.rightMargin: -6
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: "Close"

                    background: Rectangle {
                        radius: Math.min(14, theme.radius)
                        color: closeButton.hovered || closeButton.down
                               ? (theme.colors.sideRowSelected || theme.colors.selection)
                               : (theme.colors.background)
                    }

                    contentItem: Item {
                        HelpGlyph {
                            anchors.centerIn: parent
                            name: "close"
                            size: 14
                            color: theme.foreground
                        }
                    }

                    onClicked: root.closeRequested()
                }
            }
        }
    }
}
