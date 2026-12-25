import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "planBadge.js" as Plan

// The Settings rail (account chip, grouped panes, version) beside the pane.
Item {
    id: layout

    // [{id, title, panes: [{id, title}]}]
    property var groups: []
    property string selectedPane: "general"
    property string version: ""
    property bool signedIn: false
    property string accountName: ""
    property string accountEmail: ""
    property string planName: ""
    property real usageFraction: -1
    property string usageTooltip: ""
    default property alias content: host.data
    signal paneSelected(string id)

    readonly property string versionText: version === "" ? "" : "Kivi " + version.split("+")[0]
    readonly property string planBadgeText: Plan.planBadge(planName)

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    implicitWidth: 960
    implicitHeight: 640

    Rectangle {
        anchors.fill: parent
        color: theme.background
    }

    Item {
        id: rail
        width: Math.min(232, Math.max(168, Math.round(layout.width * 0.3)))
        height: parent.height

        AbstractButton {
            id: chip
            objectName: "SettingsPage.AccountChip"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            anchors.topMargin: 30
            height: 48
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.Button
            Accessible.name: "Account: " + avatar.displayName
            ToolTip.visible: hovered
            ToolTip.text: layout.usageTooltip !== "" ? layout.usageTooltip : "Account"
            onClicked: layout.paneSelected("account")

            background: Rectangle {
                radius: Math.min(8, theme.radius)
                color: chip.hovered ? theme.colors.sideRowHover : "transparent"
                border.width: chip.visualFocus ? 2 : 0
                border.color: theme.accent
            }

            contentItem: RowLayout {
                spacing: 10

                SettingsAvatar {
                    id: avatar
                    Layout.leftMargin: 4
                    name: layout.accountName
                    email: layout.accountEmail
                    signedIn: layout.signedIn
                    usageFraction: layout.usageFraction
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    RowLayout {
                        spacing: 6
                        Label {
                            objectName: "chipName"
                            Layout.fillWidth: true
                            Layout.maximumWidth: Math.ceil(implicitWidth)
                            text: avatar.displayName
                            color: theme.foreground
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "chipPlanBadge"
                            visible: layout.signedIn && layout.planBadgeText !== ""
                            text: layout.planBadgeText
                            color: theme.colors.accentText
                            font.pixelSize: 9
                            font.bold: true
                            font.italic: true
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "Personal"
                        color: theme.colors.inkTertiary
                        font.pixelSize: 13
                    }
                }
            }
        }

        Flickable {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: chip.bottom
            anchors.bottom: footer.top
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: 8
            clip: true
            contentHeight: paneList.implicitHeight + 24
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: paneList
                width: parent.width
                topPadding: 8
                spacing: 16

                Repeater {
                    model: layout.groups

                    Column {
                        id: group
                        required property var modelData
                        width: paneList.width
                        spacing: 2

                        Label {
                            objectName: "Settings.Group." + group.modelData.id
                            visible: group.modelData.title !== ""
                            width: parent.width
                            leftPadding: 10
                            bottomPadding: 2
                            text: group.modelData.title
                            color: theme.colors.inkTertiary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Repeater {
                            model: group.modelData.panes

                            AbstractButton {
                                id: paneRow
                                required property var modelData
                                readonly property bool selected: layout.selectedPane === modelData.id
                                objectName: "Settings.Pane." + modelData.id
                                width: group.width
                                height: 36
                                focusPolicy: Qt.StrongFocus
                                Accessible.role: Accessible.Button
                                Accessible.name: modelData.title
                                Accessible.description: selected ? "Selected settings pane" : ""
                                Accessible.onPressAction: layout.paneSelected(modelData.id)
                                onClicked: layout.paneSelected(modelData.id)

                                background: Rectangle {
                                    radius: Math.min(8, theme.radius)
                                    color: paneRow.selected ? theme.colors.sideRowSelected
                                           : paneRow.hovered ? theme.colors.sideRowHover : "transparent"
                                    border.width: paneRow.visualFocus ? 2 : 0
                                    border.color: theme.accent
                                }
                                contentItem: Label {
                                    leftPadding: 10
                                    rightPadding: 10
                                    text: paneRow.modelData.title
                                    color: paneRow.selected ? theme.foreground : theme.colors.inkSecondary
                                    font.pixelSize: 15
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }

        Column {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 12
            spacing: 10

            Rectangle {
                width: parent.width
                height: 1
                color: theme.colors.border1
            }
            Label {
                objectName: "versionFooter"
                visible: layout.versionText !== ""
                leftPadding: 10
                text: layout.versionText
                color: theme.colors.inkTertiary
                font.pixelSize: 13
                ToolTip.visible: versionHover.hovered
                ToolTip.text: "The build you’re running"

                HoverHandler { id: versionHover }
            }
        }
    }

    Rectangle {
        id: rule
        anchors.left: rail.right
        width: 1
        height: parent.height
        color: theme.colors.border1
    }

    Item {
        id: host
        objectName: "paneHost"
        anchors.left: rule.right
        anchors.right: parent.right
        height: parent.height
        clip: true
    }
}
