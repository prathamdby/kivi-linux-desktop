import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One dictionary correction: struck-through heard form, arrow, fixed word.
Item {
    id: root

    property string heard: ""
    property string right: ""
    property string tooltipText: ""
    property string accessibleName: heard.length > 0
                                    ? "Kivi heard " + heard + " and writes " + right
                                    : right
    property real arrowWidth: 22
    property real spacing: 6

    implicitHeight: 20
    width: parent ? parent.width : 200

    RowLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: root.spacing

        Item {
            visible: root.heard.length > 0
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            implicitHeight: 20

            Text {
                id: heardText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: root.heard
                color: theme.colors.inkSecondary || theme.muted || theme.foreground
                font.pixelSize: 15
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            Rectangle {
                anchors.left: heardText.left
                anchors.right: heardText.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 1
                height: 1
                color: theme.colors.danger || theme.colors.red || "#c0392b"
                visible: heardText.implicitWidth > 0
            }
        }

        RecordIcon {
            visible: root.heard.length > 0
            name: "arrow-right"
            width: root.arrowWidth
            height: 12
            color: theme.colors.accentText || theme.accent
            strokeWidth: 1.6
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            id: rightText
            Layout.minimumWidth: 0
            Layout.maximumWidth: Math.max(0, root.width - (root.heard.length > 0
                                                         ? root.arrowWidth + 2 * root.spacing : 0))
            Layout.preferredWidth: implicitWidth
            Layout.fillWidth: root.heard.length === 0
            Layout.alignment: Qt.AlignVCenter
            text: root.right
            color: theme.colors.foreground || theme.foreground
            font.pixelSize: 15
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            maximumLineCount: 1
        }
    }

    HoverHandler {
        id: hoverArea
    }
    ToolTip.text: root.tooltipText
    ToolTip.visible: hoverArea.hovered && root.tooltipText.length > 0
    ToolTip.delay: 400

    Accessible.role: Accessible.StaticText
    Accessible.name: accessibleName
}
