import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import ".."
import "Corners.js" as Corners

Item {
    id: confirm

    property string title: qsTr("Sign out")
    property string caption: qsTr("History stays safe on this PC.")
    property string idleLabel: qsTr("Sign out")
    property string confirmLabel: qsTr("Confirm sign out")
    property string busyLabel: qsTr("Signing out…")
    property bool busy: false
    property int armMs: 5000
    property bool armed: false
    property Item outsideGuard: null
    signal confirmed()

    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight

    function disarm() {
        armed = false
        armTimer.stop()
    }

    function pressIsOnButton(source, x, y) {
        const local = signOutButton.mapFromItem(source, x, y)
        return signOutButton.contains(local)
    }

    function installOutsideGuard() {
        const host = Window.window
        if (!host || outsideGuard)
            return
        outsideGuard = outsideCatcher.createObject(host.contentItem, {"guard": confirm})
    }

    Timer {
        id: armTimer
        interval: confirm.armMs
        onTriggered: confirm.disarm()
    }

    RowLayout {
        id: row
        width: confirm.width > 0 ? confirm.width : implicitWidth
        spacing: 16

        ColumnLayout {
            spacing: 2
            Label {
                text: confirm.title
                color: theme.foreground
                font.family: theme.readingFont
                font.pixelSize: 15
            }
            Label {
                text: confirm.caption
                color: theme.colors.inkSecondary || theme.foreground
                font.family: theme.readingFont
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }

        Item { Layout.fillWidth: true }

        Button {
            id: signOutButton
            objectName: "signOutButton"
            text: confirm.busy ? confirm.busyLabel : (confirm.armed ? confirm.confirmLabel : confirm.idleLabel)
            enabled: !confirm.busy
            Accessible.name: text
            onActiveFocusChanged: {
                if (!activeFocus && confirm.armed)
                    confirm.disarm()
            }
            onClicked: {
                if (confirm.busy)
                    return
                if (!confirm.armed) {
                    confirm.armed = true
                    armTimer.restart()
                    confirm.installOutsideGuard()
                    return
                }
                confirm.disarm()
                confirm.confirmed()
            }

            HintTip {
                visible: signOutButton.hovered && confirm.armed && !confirm.busy
                text: qsTr("Click again to confirm")
                cornerRadius: Corners.control
            }

            background: Rectangle {
                implicitWidth: 148
                implicitHeight: 34
                radius: height / 2
                color: !parent.enabled
                       ? (theme.colors.sideRowSelected || theme.colors.border1)
                       : confirm.armed ? (theme.colors.danger || theme.colors.error) : (theme.colors.surface2 || theme.background)
                border.width: confirm.armed ? 0 : 1
                border.color: theme.colors.border1 || theme.foreground
            }
            contentItem: Text {
                text: parent.text
                color: confirm.armed && parent.enabled ? (theme.colors.surface2 || "#FFFFFF") : theme.foreground
                font.family: theme.readingFont
                font.pixelSize: 14
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    Component {
        id: outsideCatcher
        MouseArea {
            id: catcher
            property Item guard
            anchors.fill: parent
            z: 10000
            enabled: guard && guard.armed
            onPressed: function(mouse) {
                mouse.accepted = false
                if (guard && !guard.pressIsOnButton(catcher, mouse.x, mouse.y))
                    guard.disarm()
            }
        }
    }
}
