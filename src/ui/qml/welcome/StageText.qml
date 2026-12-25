import QtQuick

// Centred, wrapping copy on the walkthrough's 1180 by 760 stage.
Text {
    property bool heading: false

    color: theme.foreground
    font.family: heading ? theme.displayFont : Qt.application.font.family
    font.pixelSize: heading ? 44 : 18
    horizontalAlignment: Text.AlignHCenter
    wrapMode: Text.Wrap
}
