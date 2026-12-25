import QtQuick

// Stands in for a contact photo in the practice apps.
Rectangle {
    property string name

    implicitWidth: 32
    implicitHeight: 32
    radius: width / 2
    color: theme.colors.accentWash

    Text {
        anchors.centerIn: parent
        text: parent.name.charAt(0).toUpperCase()
        color: theme.foreground
        font.family: theme.displayFont
        font.pixelSize: Math.round(parent.width * 0.45)
    }
}
