import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "shortcutsUndoToast"
    implicitWidth: 360
    implicitHeight: 48
    radius: Math.min(10, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

    property string message: ""
    property string actionLabel: "Undo"
    property int duration: 5000
    signal undoRequested()
    signal dismissed()

    Timer {
        id: autoDismiss
        interval: root.duration
        running: root.visible && root.duration > 0
        onTriggered: {
            root.visible = false;
            root.dismissed();
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 8
        spacing: 12
        Label {
            objectName: "shortcutsUndoToastText"
            Layout.fillWidth: true
            text: root.message
            color: theme.foreground
            font.pixelSize: 13
            elide: Text.ElideRight
            Accessible.role: Accessible.StaticText
            Accessible.name: root.message
        }
        Button {
            objectName: "shortcutsUndoButton"
            implicitHeight: 32
            flat: true
            text: root.actionLabel
            Accessible.name: root.actionLabel
            Material.roundedScale: theme.radius
            onClicked: {
                autoDismiss.stop();
                root.visible = false;
                root.undoRequested();
            }
        }
    }
}
