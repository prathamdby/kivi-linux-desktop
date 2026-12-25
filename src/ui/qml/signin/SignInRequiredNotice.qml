import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."
import "Corners.js" as Corners

Rectangle {
    id: notice
    objectName: "signInRequiredNotice"

    property bool lowercaseButtons: false
    signal tryAgain()
    signal quit()

    implicitWidth: 420
    implicitHeight: column.implicitHeight + 48
    color: theme.colors.surface1 || theme.background
    border.color: theme.colors.border1 || theme.foreground
    border.width: 1
    radius: Corners.dialog

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 24
        spacing: 16

        Label {
            objectName: "signInRequiredTitle"
            Layout.fillWidth: true
            text: qsTr("Sign in required")
            color: theme.foreground
            font.family: theme.displayFont
            font.pixelSize: 22
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "signInRequiredBody"
            Layout.fillWidth: true
            text: qsTr("You need to sign in to access the Kivi app.\n\nTry again?")
            color: theme.foreground
            font.family: theme.readingFont
            font.pixelSize: 15
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                objectName: "quitKiviButton"
                text: notice.lowercaseButtons ? qsTr("quit Kivi") : qsTr("Quit Kivi")
                flat: true
                Material.foreground: theme.foreground
                Material.roundedScale: Corners.control
                onClicked: notice.quit()
            }
            PrimaryButton {
                objectName: "tryAgainButton"
                Layout.preferredHeight: 34
                Layout.maximumHeight: 34
                cornerRadius: Corners.control
                text: notice.lowercaseButtons ? qsTr("try again") : qsTr("Try again")
                onClicked: notice.tryAgain()
            }
        }
    }
}
