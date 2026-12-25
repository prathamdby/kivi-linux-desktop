import QtQuick
import ".."

// The one main button of a walkthrough page.
PrimaryButton {
    id: button

    implicitWidth: 220
    implicitHeight: 52
    font.pixelSize: 17
    focusPolicy: Qt.StrongFocus
    Keys.onReturnPressed: button.clicked()
    Keys.onEnterPressed: button.clicked()

    Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        visible: button.visualFocus
        color: "transparent"
        border.width: 2
        border.color: theme.accent
        radius: Math.min(11, theme.radius + 3)
    }
}
