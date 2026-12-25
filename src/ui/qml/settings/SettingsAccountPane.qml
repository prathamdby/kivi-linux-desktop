import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "planBadge.js" as Plan

SettingsPane {
    id: pane
    title: "Account"

    property bool signedIn: false
    property string accountName: ""
    property string accountEmail: ""
    property string planName: ""
    property real usageFraction: -1
    property bool signingOut: false
    readonly property string planBadgeText: Plan.planBadge(planName)
    signal signOutRequested()

    Rectangle {
        objectName: "profileCard"
        Layout.fillWidth: true
        Layout.bottomMargin: 32
        implicitHeight: card.implicitHeight + 40
        radius: Math.min(16, theme.radius)
        color: theme.colors.surface1

        RowLayout {
            id: card
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: 20
            spacing: 16

            SettingsAvatar {
                id: avatar
                diameter: 52
                name: pane.accountName
                email: pane.accountEmail
                signedIn: pane.signedIn
                usageFraction: pane.usageFraction
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        objectName: "profileName"
                        Layout.fillWidth: true
                        Layout.maximumWidth: Math.ceil(implicitWidth)
                        text: avatar.displayName
                        color: theme.foreground
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Label {
                        objectName: "accountPlanBadge"
                        visible: pane.signedIn && pane.planBadgeText !== ""
                        text: pane.planBadgeText
                        color: theme.colors.accentText
                        font.pixelSize: 11
                        font.bold: true
                    }
                    Item { Layout.fillWidth: true }
                }
                Label {
                    objectName: "profileEmail"
                    visible: pane.signedIn && pane.accountEmail !== "" && pane.accountEmail !== "\u2014"
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    text: pane.accountEmail
                    color: theme.colors.inkSecondary
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
                Label {
                    objectName: "profileWorkspace"
                    Layout.fillWidth: true
                    Layout.topMargin: 5
                    text: "Personal workspace"
                    color: theme.colors.inkTertiary
                    font.pixelSize: 13
                }
            }
        }
    }

    SettingsSection {
        title: "Session"

        SettingsRow {
            objectName: "Settings.Control.sign_out"
            label: "Sign out"
            caption: "History stays safe on this PC."

            SettingsConfirmButton {
                objectName: "signOutButton"
                title: "Sign out"
                confirmation: "Confirm sign out"
                busyText: "Signing out…"
                busy: pane.signingOut
                alwaysDestructive: true
                enabled: !pane.signingOut
                onConfirmed: pane.signOutRequested()
            }
        }
    }
}
