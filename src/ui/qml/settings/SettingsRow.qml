import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A label and caption with its control on the right, or below when narrow.
Item {
    id: row

    property string label: ""
    property string caption: ""
    property string info: ""
    default property alias control: slot.data

    Layout.fillWidth: true
    implicitHeight: Math.max(60, grid.implicitHeight + 24)

    GridLayout {
        id: grid
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        columns: row.width - 20 - slot.implicitWidth >= 220 ? 2 : 1
        columnSpacing: 16
        rowSpacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.ceil(implicitWidth)
                    text: row.label
                    color: theme.foreground
                    font.pixelSize: 15
                    wrapMode: Text.Wrap
                }
                Rectangle {
                    objectName: "rowInfo"
                    visible: row.info !== ""
                    implicitWidth: 15
                    implicitHeight: 15
                    radius: 8
                    color: "transparent"
                    border.color: infoHover.hovered || activeFocus ? theme.foreground : theme.colors.inkTertiary
                    activeFocusOnTab: visible
                    Accessible.role: Accessible.StaticText
                    Accessible.name: row.info
                    ToolTip.visible: infoHover.hovered || activeFocus
                    ToolTip.text: row.info

                    Text {
                        anchors.centerIn: parent
                        text: "i"
                        color: parent.border.color
                        font.pixelSize: 10
                        font.italic: true
                    }
                    HoverHandler { id: infoHover }
                }
                Item { Layout.fillWidth: true }
            }

            Label {
                visible: row.caption !== ""
                Layout.fillWidth: true
                text: row.caption
                color: theme.colors.inkSecondary
                font.pixelSize: 13
                lineHeight: 18
                lineHeightMode: Text.FixedHeight
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            id: slot
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            spacing: 6
        }
    }
}
