import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property string rowId: ""
    property string title: ""
    property string hint: ""
    property string glyph: "spark"
    property bool highlighted: false
    signal activated()

    objectName: rowId
    Layout.fillWidth: true
    implicitHeight: 36

    Accessible.role: Accessible.MenuItem
    Accessible.name: title
    Accessible.description: hint

    Rectangle {
        id: fill
        anchors.fill: parent
        radius: Math.min(8, theme.radius)
        color: theme.colors.background
        opacity: root.highlighted || rowMouse.containsMouse || rowMouse.pressed ? 1 : 0
    }

    HelpGlyph {
        x: 12
        y: 10
        size: 16
        name: root.glyph
        color: theme.colors.inkSecondary || theme.colors.muted
    }

    RowLayout {
        x: 40
        y: 0
        width: root.width - 52
        height: root.height
        spacing: 8

        Label {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            text: root.title
            color: theme.foreground
            font.pixelSize: 14
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        Label {
            Layout.alignment: Qt.AlignVCenter
            visible: root.hint !== ""
            text: root.hint
            color: theme.colors.inkSecondary || theme.colors.muted
            font.pixelSize: 12
            verticalAlignment: Text.AlignVCenter
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.activated()
    }
}
