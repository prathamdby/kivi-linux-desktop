import QtQuick
import QtQuick.Controls

// A quiet text button: Back, Skip, and the in-page links.
Button {
    id: link

    property bool accent: false

    implicitHeight: 36
    padding: 8
    opacity: enabled ? 1 : 0.45
    Keys.onReturnPressed: link.clicked()
    Keys.onEnterPressed: link.clicked()
    background: Rectangle {
        color: "transparent"
        radius: Math.min(8, theme.radius)
        border.width: link.visualFocus ? 2 : 0
        border.color: theme.accent
    }
    contentItem: Text {
        text: link.text
        color: link.accent || link.hovered ? theme.accent : theme.colors.muted
        font.pixelSize: 16
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
