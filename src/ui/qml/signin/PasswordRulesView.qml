import QtQuick

Row {
    id: rules

    property bool length: false
    property bool number: false
    property bool mixed: false
    property string help: ""

    spacing: 14
    Accessible.name: qsTr("Your password needs at least 8 characters, a number, and uppercase and lowercase letters.")
    Accessible.description: help

    component Rule: Text {
        property bool met: false
        color: met ? (theme.colors.green || theme.accent) : (theme.colors.inkSecondary || theme.foreground)
        font.pixelSize: 12
        font.family: theme.readingFont
    }

    Rule { text: qsTr("•  8+ characters"); met: rules.length }
    Rule { text: qsTr("•  a number"); met: rules.number }
    Rule { text: qsTr("•  upper & lowercase"); met: rules.mixed }
}
