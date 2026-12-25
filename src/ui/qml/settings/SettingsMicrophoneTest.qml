import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The "Test your mic" card. The test itself runs in Kivi::MicTest.
ColumnLayout {
    id: card

    property bool testing: false
    property string notice: ""
    property bool noticeFailed: false
    property bool meterVisible: false
    property real meterFraction: 0
    property bool accessAvailable: true
    signal toggleRequested()
    // The test must stop when the card leaves the screen.
    signal shownChanged(bool shown)

    Layout.fillWidth: true
    spacing: 10

    onVisibleChanged: shownChanged(visible)
    Component.onDestruction: shownChanged(false)

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        Layout.topMargin: 14

        Label {
            Layout.fillWidth: true
            text: "Test your mic"
            color: theme.foreground
            font.pixelSize: 15
        }
        SettingsButton {
            objectName: "micTestButton"
            text: card.testing ? "Stop" : "Speak to test"
            enabled: card.testing || card.accessAvailable
            Accessible.name: card.testing ? "Stop microphone test" : "Speak to test microphone"
            Accessible.description: "Tests the microphone on this PC. Nothing is sent or saved."
            onClicked: card.toggleRequested()
        }
    }
    Label {
        objectName: "micTestNotice"
        visible: card.notice !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        text: card.notice
        color: card.noticeFailed ? theme.colors.stateProcessing : theme.colors.inkTertiary
        font.pixelSize: 13
        wrapMode: Text.Wrap
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    Rectangle {
        objectName: "micTestMeter"
        visible: card.meterVisible
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        implicitHeight: 8
        radius: 4
        color: theme.colors.surface1
        border.color: theme.colors.border1

        Rectangle {
            objectName: "micTestFill"
            width: parent.width * Math.max(0, Math.min(1, card.meterFraction))
            height: parent.height
            radius: 4
            color: theme.colors.stateListening
        }
    }
}
