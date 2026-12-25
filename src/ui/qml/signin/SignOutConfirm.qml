import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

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
    signal confirmed()

    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight

    Timer {
        id: armTimer
        interval: confirm.armMs
        onTriggered: confirm.armed = false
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
            objectName: "signOutButton"
            text: confirm.busy ? confirm.busyLabel : (confirm.armed ? confirm.confirmLabel : confirm.idleLabel)
            enabled: !confirm.busy
            focusPolicy: Qt.NoFocus
            Accessible.name: text
            ToolTip.visible: hovered && confirm.armed && !confirm.busy
            ToolTip.text: qsTr("Click again to confirm")
            onClicked: {
                if (confirm.busy)
                    return
                if (!confirm.armed) {
                    confirm.armed = true
                    armTimer.restart()
                    return
                }
                armTimer.stop()
                confirm.confirmed()
            }

            background: Rectangle {
                implicitWidth: 148
                implicitHeight: 40
                radius: Math.min(8, Math.max(0, theme.radius))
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
}
