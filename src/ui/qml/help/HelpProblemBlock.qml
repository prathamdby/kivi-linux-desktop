import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property string kind: "microphone"
    property string problemTitle: ""
    property string problemLine: ""
    signal fixRequested(string kind)

    readonly property string kindName: kind === "microphone" ? "Microphone" : "Offline"

    objectName: "HelpMenu.Problem." + kindName
    Layout.fillWidth: true
    implicitHeight: blockRow.implicitHeight + 20
    radius: Math.min(8, theme.radius)
    color: Qt.rgba(252 / 255, 81 / 255, 48 / 255, 0.09)

    Accessible.role: Accessible.Grouping
    Accessible.name: problemTitle + ". " + problemLine

    RowLayout {
        id: blockRow
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        Rectangle {
            implicitWidth: 8
            implicitHeight: 8
            Layout.preferredWidth: 8
            Layout.preferredHeight: 8
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 5
            radius: 4
            color: "#FC5130"
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: root.problemTitle
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                text: root.problemLine
                color: theme.colors.inkSecondary || theme.colors.muted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }

        AbstractButton {
            id: fixButton
            objectName: "HelpMenu.Fix." + root.kindName
            Layout.alignment: Qt.AlignTop
            Layout.leftMargin: 4
            implicitWidth: fixLabel.implicitWidth + 20
            implicitHeight: 28
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.Button
            Accessible.name: "Fix: " + root.problemTitle

            background: Rectangle {
                radius: Math.min(6, theme.radius)
                color: fixButton.hovered || fixButton.down
                       ? (theme.colors.sideRowHover || theme.colors.selection)
                       : (theme.colors.background)
            }

            contentItem: Label {
                id: fixLabel
                text: "Fix"
                color: theme.foreground
                font.pixelSize: 13
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            onClicked: root.fixRequested(root.kind)
        }
    }
}
