import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Corners.js" as Corners

GridLayout {
    id: root

    property string title: ""
    property string caption: ""
    property string info: ""
    default property alias content: controlSlot.data

    Layout.fillWidth: true
    columns: width >= 560 ? 2 : 1
    columnSpacing: 24
    rowSpacing: 8

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            spacing: 5

            Label {
                objectName: "settingRowTitle"
                text: root.title
                font.pixelSize: 14
            }
            Item {
                id: infoDot
                objectName: "settingRowInfo"
                visible: root.info !== ""
                implicitWidth: 14
                implicitHeight: 14
                Accessible.name: root.info

                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: 1
                    border.color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                }
                Label {
                    anchors.centerIn: parent
                    text: "i"
                    font.pixelSize: 9
                    font.weight: Font.DemiBold
                    color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                }
                HoverHandler { id: infoHover }
                HintTip {
                    visible: infoHover.hovered
                    text: root.info
                    delay: 250
                    cornerRadius: Corners.control
                }
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            objectName: "settingRowCaption"
            Layout.fillWidth: true
            visible: text !== ""
            text: root.caption
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
    }

    ColumnLayout {
        id: controlSlot
        Layout.preferredWidth: 320
        Layout.fillWidth: root.columns === 1
        spacing: 4
    }
}
