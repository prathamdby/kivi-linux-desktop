import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "shortcutsAtLimitCallout"
    implicitHeight: 48
    implicitWidth: 640
    radius: Math.min(10, Math.max(0, theme.radius))
    color: theme.colors.surface2 || theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

    property int activeLimit: 500
    function grouped(n) {
        return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
    }
    readonly property string message: "You have " + grouped(activeLimit) + " shortcuts, the most Kivi keeps. Delete one to add another."

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 10
        Label {
            text: "ⓘ"
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 14
            Accessible.ignored: true
        }
        Label {
            objectName: "shortcutsAtLimitText"
            Layout.fillWidth: true
            text: root.message
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            wrapMode: Text.Wrap
            elide: Text.ElideRight
        }
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: message
}
