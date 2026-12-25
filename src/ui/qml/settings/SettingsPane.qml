import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One Settings pane: its title and a scrolling column of content.
Item {
    id: pane

    property string title: ""
    default property alias content: column.data
    readonly property alias flickable: flick

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    implicitWidth: 640
    implicitHeight: 560

    function reveal(item) {
        const top = item.mapToItem(flick.contentItem, 0, 0).y;
        if (top < flick.contentY)
            flick.contentY = top;
        else if (top + item.height > flick.contentY + flick.height)
            flick.contentY = top + item.height - flick.height;
    }

    Rectangle {
        anchors.fill: parent
        color: theme.background
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: outer.implicitHeight + 78
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: outer
            x: 22
            y: 30
            width: Math.max(0, Math.min(784, flick.width) - 44)
            spacing: 0

            Label {
                objectName: "paneTitle"
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.bottomMargin: 20
                text: pane.title
                color: theme.foreground
                font.family: theme.displayFont
                font.pixelSize: 32
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
                Accessible.name: pane.title
            }

            ColumnLayout {
                id: column
                Layout.fillWidth: true
                spacing: 0
            }
        }
    }
}
