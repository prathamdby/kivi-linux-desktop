import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: card
    objectName: cardState.id || "Record.Space.Voice"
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
    readonly property color bubbleFill: theme.colors.surface2 || theme.colors.selection || theme.background
    readonly property color bubbleInk: theme.foreground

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
            objectName: "recordVoiceName"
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
                objectName: "recordVoiceHeadline"
                text: card.cardState.headline || ""
                color: theme.foreground
                font.pixelSize: 32
                font.family: theme.displayFont
                Layout.alignment: Qt.AlignBottom
            }
        }

        Label {
            objectName: "recordVoiceSub"
            visible: (card.cardState.sub || "").length > 0
            Layout.fillWidth: true
            Layout.topMargin: 2
            text: card.cardState.sub || ""
            wrapMode: Text.Wrap
            color: card.secondaryColor
            font.pixelSize: 13
        }

        Row {
            visible: card.cardState.used === true
            Layout.topMargin: 10
            spacing: 26

            Repeater {
                model: card.cardState.used === true ? [card.cardState.edits || ({}), card.cardState.asks || ({})] : []
                delegate: Column {
                    id: stat
                    required property var modelData
                    required property int index
                    objectName: index === 0 ? "recordVoiceEdits" : "recordVoiceAsks"
                    spacing: 0
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.accessibleName || ""
                    ToolTip.text: modelData.tip || ""
                    ToolTip.visible: statHover.hovered && (modelData.tip || "").length > 0

                    HoverHandler { id: statHover }

                    Label {
                        objectName: stat.objectName + "Number"
                        text: stat.modelData.number || ""
                        color: theme.foreground
                        font.pixelSize: 32
                        font.family: theme.displayFont
                        height: 36
                    }
                    Label {
                        objectName: stat.objectName + "Caption"
                        text: stat.modelData.caption || ""
                        color: card.secondaryColor
                        font.pixelSize: 13
                        height: 18
                    }
                }
            }
        }

        Label {
            objectName: "recordVoiceAskLabel"
            visible: (card.cardState.askLabel || "").length > 0
            Layout.topMargin: 14
            Layout.preferredHeight: 20
            text: card.cardState.askLabel || ""
            color: theme.foreground
            font.pixelSize: 15
            font.weight: Font.DemiBold
        }

        Column {
            visible: (card.cardState.bubbles || []).length > 0
            Layout.topMargin: card.cardState.used === true ? 8 : 14
            spacing: 8

            Repeater {
                model: card.cardState.bubbles || []
                delegate: Rectangle {
                    id: bubble
                    required property string modelData
                    required property int index
                    objectName: "recordVoiceBubble" + index
                    implicitWidth: bubbleMetric.implicitWidth + 24
                    implicitHeight: bubbleMetric.implicitHeight + 14
                    width: Math.min(implicitWidth, Math.max(40, layout.width))
                    height: implicitHeight
                    radius: height / 2
                    color: card.bubbleFill

                    Text {
                        id: bubbleMetric
                        visible: false
                        text: bubble.modelData
                        font: bubbleText.font
                    }

                    Label {
                        id: bubbleText
                        objectName: "recordVoiceBubbleText" + index
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        text: bubbleMetric.text
                        color: card.bubbleInk
                        font.pixelSize: 15
                        elide: Text.ElideRight
                    }
                }
            }
        }

        Item { Layout.fillHeight: true; Layout.minimumHeight: 0 }

        Rectangle {
            objectName: "recordVoiceFoot"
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
                Label {
                    objectName: "recordVoiceFootText"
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
