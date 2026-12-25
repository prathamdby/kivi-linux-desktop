import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: card
    objectName: cardState.id || "Record.Space.Dictionary"
    implicitWidth: 240
    implicitHeight: layout.implicitHeight + 32
    radius: Math.min(16, Math.max(0, theme.radius))
    color: cardHover.hovered
           ? (theme.colors.surface2 || theme.colors.selection || theme.colors.surface1 || theme.background)
           : (theme.colors.surface1 || theme.background)
    border.width: activeFocus ? 2 : 0
    border.color: theme.accent

    property var cardState: ({})
    property bool reduceMotion: false
    readonly property real pressedScale: 0.985
    readonly property bool pressAnimates: !reduceMotion
    readonly property color secondaryColor: theme.colors.inkSecondary || theme.colors.muted || theme.foreground

    signal clicked()
    signal footClicked()

    scale: cardPress.pressed ? pressedScale : 1
    transformOrigin: Item.Center
    Accessible.role: Accessible.Button
    Accessible.name: cardState.accessibleName || ""

    Behavior on scale {
        enabled: card.pressAnimates
        NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
    }

    HoverHandler { id: cardHover }

    MouseArea {
        id: cardPress
        anchors.fill: parent
        z: 0
        cursorShape: Qt.PointingHandCursor
        onClicked: card.clicked()
    }

    ColumnLayout {
        id: layout
        z: 1
        anchors.fill: parent
        anchors.leftMargin: 18
        anchors.topMargin: 16
        anchors.rightMargin: 16
        anchors.bottomMargin: 16
        spacing: 0

        Label {
            objectName: "recordDictionaryName"
            Layout.fillWidth: true
            Layout.minimumHeight: 20
            text: card.cardState.name || ""
            color: theme.foreground
            font.pixelSize: 15
            font.weight: Font.DemiBold
            font.family: theme.displayFont
            elide: Text.ElideRight
        }

        RowLayout {
            visible: (card.cardState.headline || "").length > 0
            Layout.topMargin: 10
            Layout.bottomMargin: (card.cardState.unit || "").length > 0 ? 6 : 0
            spacing: 6

            Label {
                objectName: "recordDictionaryHeadline"
                text: card.cardState.headline || ""
                color: theme.foreground
                font.pixelSize: 32
                font.family: theme.displayFont
                Layout.alignment: Qt.AlignBottom
            }
            Label {
                objectName: "recordDictionaryUnit"
                visible: (card.cardState.unit || "").length > 0
                text: card.cardState.unit || ""
                color: card.secondaryColor
                font.pixelSize: 15
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 7
            }
        }

        Label {
            objectName: "recordDictionarySub"
            visible: (card.cardState.sub || "").length > 0
            Layout.fillWidth: true
            Layout.topMargin: 2
            text: card.cardState.sub || ""
            wrapMode: Text.Wrap
            color: card.secondaryColor
            font.pixelSize: 13
        }

        Column {
            visible: (card.cardState.chips || []).length > 0
            Layout.topMargin: 14
            spacing: 6

            Repeater {
                model: card.cardState.chips || []
                delegate: Rectangle {
                    id: chip
                    required property string modelData
                    required property int index
                    objectName: "recordDictionaryChip" + index
                    implicitWidth: chipText.implicitWidth + 20
                    height: 26
                    radius: 13
                    color: theme.colors.surface2 || theme.colors.selection || theme.background
                    border.width: 1
                    border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection

                    Label {
                        id: chipText
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        text: chip.modelData
                        color: theme.foreground
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                }
            }
        }

        Column {
            visible: (card.cardState.fixes || []).length > 0
            Layout.fillWidth: true
            Layout.topMargin: 14
            spacing: card.cardState.mode === "empty" ? 10 : 8

            Repeater {
                model: card.cardState.fixes || []
                delegate: RecordSpaceFixRow {
                    id: fix
                    required property var modelData
                    required property int index
                    objectName: "recordDictionaryFix" + index
                    width: layout.width
                    heard: modelData.heard || ""
                    written: modelData.right || ""
                    tip: modelData.tip || ""
                    spacing: modelData.spacing || 6
                    accessibleName: modelData.accessibleName || ""
                }
            }
        }

        Item { Layout.fillHeight: true; Layout.minimumHeight: 0 }

        Rectangle {
            objectName: "recordDictionaryFoot"
            visible: (card.cardState.foot || "").length > 0
            Layout.topMargin: visible ? 14 : 0
            Layout.alignment: Qt.AlignLeft
            Layout.preferredWidth: footRow.implicitWidth + 24
            Layout.preferredHeight: visible ? 32 : 0
            radius: Math.min(10, Math.max(0, theme.radius))
            color: footHover.hovered
                   ? (theme.light ? (theme.colors.selection || theme.colors.surface1) : (theme.colors.background || theme.background))
                   : (theme.colors.surface2 || theme.colors.selection || theme.background)
            Accessible.role: Accessible.Button
            Accessible.name: card.cardState.foot || ""

            Row {
                id: footRow
                anchors.centerIn: parent
                spacing: 7

                Item {
                    visible: card.cardState.footIcon === "plus"
                    width: 15
                    height: 15
                    Rectangle {
                        objectName: "recordDictionaryPlus"
                        width: 11
                        height: 1.53
                        anchors.centerIn: parent
                        color: theme.foreground
                    }
                    Rectangle {
                        width: 1.53
                        height: 11
                        anchors.centerIn: parent
                        color: theme.foreground
                    }
                }

                Label {
                    objectName: "recordDictionaryFootText"
                    text: card.cardState.foot || ""
                    color: theme.foreground
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
            }

            HoverHandler { id: footHover }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: card.footClicked()
            }
        }
    }
}
