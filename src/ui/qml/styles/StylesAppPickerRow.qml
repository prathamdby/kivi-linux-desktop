import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import ".."

FocusScope {
    id: rowRoot
    objectName: "stylesAppPickerRow"
    implicitWidth: 460
    implicitHeight: body.height + (errorLine.visible ? errorLine.height : 0)
    width: parent ? parent.width : implicitWidth
    activeFocusOnTab: true

    property string bundleId: ""
    property string name: ""
    property string caption: ""
    property string action: ""
    property bool actionGhost: false
    property bool assigning: false
    property string error: ""
    property string iconSource: ""

    readonly property bool hasCaption: caption.trim().length > 0
    readonly property int bodyHeight: hasCaption ? 44 : 38
    readonly property bool showAction: action.length > 0 && !assigning
    readonly property string accessibleRowName: hasCaption ? (name + ", " + caption) : name
    readonly property string actionAccessibleName: action.length > 0 ? (action + " " + name) : ""
    readonly property string deleteHelp: actionGhost && action.length > 0
                                         ? ("Press Delete to " + action.toLowerCase() + " " + name)
                                         : ""
    readonly property color hoverWash: theme.colors.sideRowHover || theme.colors.selection || theme.colors.surface2

    signal activated()
    signal actionTriggered()

    function actionOpacity(pointerOnRow, keyboardInRow) {
        return (pointerOnRow || keyboardInRow) ? 1 : 0
    }

    Accessible.role: Accessible.Button
    Accessible.name: accessibleRowName
    Accessible.description: deleteHelp

    Keys.onDeletePressed: function(event) {
        if (!actionGhost || action.length === 0)
            return
        if (event.modifiers !== Qt.NoModifier)
            return
        event.accepted = true
        rowRoot.actionTriggered()
    }

    Rectangle {
        anchors.fill: parent
        color: rowMouse.containsMouse
               ? Qt.rgba(rowRoot.hoverWash.r, rowRoot.hoverWash.g, rowRoot.hoverWash.b, 0.7)
               : "transparent"
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        z: 0
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: rowRoot.activated()
    }

    Item {
        id: body
        objectName: "stylesAppPickerBody"
        z: 1
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        height: rowRoot.bodyHeight

        Row {
            anchors.left: parent.left
            anchors.right: actionSlot.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Rectangle {
                objectName: "stylesAppPickerIcon"
                width: 22
                height: 22
                radius: 6
                color: theme.colors.accentWash || theme.colors.surface2 || theme.background
                anchors.verticalCenter: parent.verticalCenter

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: rowRoot.iconSource.length > 0
                    source: rowRoot.iconSource
                    fillMode: Image.PreserveAspectFit
                }

                Label {
                    anchors.centerIn: parent
                    visible: rowRoot.iconSource.length === 0
                    text: rowRoot.name.length > 0 ? rowRoot.name.substring(0, 1).toUpperCase() : ""
                    color: theme.accent || theme.foreground
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.family: theme.displayFont
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32
                spacing: 0

                Label {
                    objectName: "stylesAppPickerName"
                    width: parent.width
                    text: rowRoot.name
                    elide: Text.ElideRight
                    color: theme.foreground
                    font.pixelSize: 15
                }

                Label {
                    objectName: "stylesAppPickerCaption"
                    visible: rowRoot.hasCaption
                    width: parent.width
                    text: rowRoot.caption
                    elide: Text.ElideRight
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                }
            }
        }

        Item {
            id: actionSlot
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(actionButton.implicitWidth, spinner.implicitWidth)
            height: Math.max(actionButton.implicitHeight, 14)

            BusyIndicator {
                id: spinner
                objectName: "stylesAppPickerSpinner"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 14
                height: 14
                visible: rowRoot.assigning
                running: visible
            }

            Item {
                id: actionWrap
                objectName: "stylesAppPickerAction"
                property string text: actionButton.text
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: actionButton.implicitWidth
                height: actionButton.implicitHeight
                visible: rowRoot.showAction
                opacity: rowRoot.actionGhost
                         ? rowRoot.actionOpacity(rowMouse.containsMouse, rowRoot.activeFocus)
                         : 1
                Accessible.role: Accessible.Button
                Accessible.name: rowRoot.actionAccessibleName

                Button {
                    id: actionButton
                    anchors.fill: parent
                    focusPolicy: Qt.NoFocus
                    padding: 0
                    leftPadding: 10
                    rightPadding: 10
                    topPadding: 4
                    bottomPadding: 4
                    implicitHeight: 26
                    text: rowRoot.action
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    Accessible.name: rowRoot.actionAccessibleName
                    Material.roundedScale: theme.radius
                    onClicked: rowRoot.actionTriggered()
                    contentItem: Label {
                        text: actionButton.text
                        color: rowRoot.actionGhost
                               ? (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                               : theme.foreground
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(8, Math.max(0, theme.radius))
                        color: rowRoot.actionGhost ? "transparent"
                                                   : (theme.colors.surface2 || theme.background)
                        border.width: rowRoot.actionGhost ? 0 : 1
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    }
                }
            }
        }
    }

    Item {
        id: errorLine
        objectName: "stylesAppPickerError"
        visible: rowRoot.error.length > 0
        x: 48
        width: parent.width - 48 - 16
        anchors.top: body.bottom
        height: visible ? errorLabel.implicitHeight + 8 : 0

        Label {
            id: errorMark
            anchors.left: parent.left
            anchors.top: parent.top
            text: "!"
            color: theme.colors.danger || theme.colors.error || theme.colors.red || theme.foreground
            font.pixelSize: 13
            font.weight: Font.Bold
        }

        Label {
            id: errorLabel
            objectName: "stylesAppPickerErrorText"
            anchors.left: errorMark.right
            anchors.leftMargin: 6
            anchors.right: parent.right
            anchors.top: parent.top
            text: rowRoot.error
            wrapMode: Text.Wrap
            color: theme.colors.danger || theme.colors.error || theme.colors.red || theme.foreground
            font.pixelSize: 13
            Accessible.name: rowRoot.error
        }
    }
}
