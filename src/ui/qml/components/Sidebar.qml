import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    required property var shell

    Layout.preferredWidth: 248
    Layout.fillHeight: true
    color: theme.colors.sideBackground || theme.background

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: theme.colors.hairline || theme.colors.border1
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        spacing: 4

        Image {
            Layout.preferredWidth: 51
            Layout.preferredHeight: 26
            Layout.leftMargin: 4
            Layout.topMargin: 24
            source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg" : "qrc:/brand/kivi-wordmark-dark.svg"
            sourceSize.width: 102
            sourceSize.height: 52
            fillMode: Image.PreserveAspectFit
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.bottomMargin: 20
            text: qsTr("you talk. kivi types.")
            color: theme.colors.sideSecondary || shell.muted
            font.pixelSize: 12
        }

        Repeater {
            model: [
                { label: qsTr("record"), page: 0, name: "navRecord" },
                { label: qsTr("history"), page: 1, name: "navHistory" },
                { label: qsTr("settings"), page: 2, name: "navSettings" },
                { label: qsTr("shortcuts"), page: 3, name: "navShortcuts" },
                { label: qsTr("dictionary"), page: 4, name: "navDictionary" },
                { label: qsTr("memory"), page: 5, name: "navMemory" },
                { label: qsTr("styles"), page: 6, name: "navStyles" },
                { label: qsTr("clipboard"), page: 7, name: "navClipboard" }
            ]
            delegate: Rectangle {
                required property var modelData
                objectName: modelData.name
                Layout.fillWidth: true
                implicitHeight: 36
                radius: Math.min(8, theme.radius)
                color: shell.page === modelData.page
                       ? (theme.colors.sideRowSelected || theme.colors.selection)
                       : (navMouse.containsMouse
                          ? (theme.colors.sideRowHover || theme.colors.surface2 || theme.background)
                          : "transparent")

                Label {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    verticalAlignment: Text.AlignVCenter
                    text: modelData.label
                    color: shell.page === modelData.page
                           ? (theme.colors.sideText || theme.foreground)
                           : (theme.colors.sideSecondary || shell.muted)
                    font.pixelSize: 14
                }
                MouseArea {
                    id: navMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: shell.page = modelData.page
                }
            }
        }

        Item { Layout.fillHeight: true }

        Button {
            id: incognitoChip
            objectName: "incognitoChip"
            visible: settingsModel.incognito
            Layout.fillWidth: true
            implicitHeight: 36
            flat: true
            focusPolicy: Qt.NoFocus
            text: qsTr("Incognito · Turn off")
            Material.roundedScale: theme.radius
            background: Rectangle {
                color: theme.colors.sideRowSelected || theme.colors.selection
                radius: Math.min(8, theme.radius)
            }
            contentItem: Label {
                text: incognitoChip.text
                font: incognitoChip.font
                color: theme.colors.sideText || theme.foreground
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                leftPadding: 10
                rightPadding: 8
                elide: Text.ElideRight
            }
            onClicked: settingsModel.setIncognito(false)
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 8
            text: accountModel.signedIn ? (accountModel.name !== "" ? accountModel.name : accountModel.email) : qsTr("Not signed in")
            textFormat: Text.PlainText
            color: theme.colors.sideText || theme.foreground
            elide: Text.ElideRight
            font.pixelSize: 13
        }
        RowLayout {
            visible: !serviceLink.outdated
            Layout.fillWidth: true
            spacing: 6
            Rectangle {
                implicitWidth: 6
                implicitHeight: 6
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: 3
                color: serviceLink.connected
                       ? (theme.colors.success || theme.colors.green || theme.accent)
                       : (theme.colors.border2 || shell.muted)
            }
            Label {
                Layout.fillWidth: true
                text: serviceLink.connected ? qsTr("service running")
                      : serviceLink.serviceFailed ? qsTr("service not running") : qsTr("starting service…")
                color: theme.colors.sideSecondary || shell.muted
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
        Label {
            Layout.fillWidth: true
            visible: accountModel.signedIn && accountModel.email !== ""
            text: accountModel.email
            textFormat: Text.PlainText
            color: theme.colors.sideSecondary || shell.muted
            font.pixelSize: 11
            elide: Text.ElideRight
        }
        Item {
            id: sidebarUsage
            objectName: "sidebarUsage"
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: accountModel.signedIn && usageModel.planUsage.loaded === true
                     && usageModel.planUsage.capped === true
            implicitHeight: sidebarUsageColumn.implicitHeight

            ColumnLayout {
                id: sidebarUsageColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                spacing: 5

                Label {
                    Layout.fillWidth: true
                    text: usageModel.planUsage.usageText || ""
                    textFormat: Text.PlainText
                    color: theme.colors.sideSecondary || shell.muted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 4
                    radius: 2
                    color: theme.colors.border1 || theme.colors.selection
                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, Number(usageModel.planUsage.fraction || 0)))
                        height: parent.height
                        radius: 2
                        color: usageModel.planUsage.high === true
                               ? (theme.colors.danger || theme.colors.error || theme.accent)
                               : theme.accent
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: (usageModel.planUsage.resetLine || "") !== ""
                    text: usageModel.planUsage.resetLine || ""
                    textFormat: Text.PlainText
                    color: theme.colors.sideSecondary || shell.muted
                    font.pixelSize: 10
                    wrapMode: Text.Wrap
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: shell.page = 2
            }
        }
    }
}
