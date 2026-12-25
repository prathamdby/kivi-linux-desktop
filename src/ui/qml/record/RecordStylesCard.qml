import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: card
    objectName: cardState.id || "Record.Space.Styles"
    implicitWidth: 240
    implicitHeight: layout.implicitHeight + 32
    radius: 16
    color: cardHover.hovered
           ? (theme.colors.surface2 || theme.colors.selection || theme.colors.surface1 || theme.background)
           : (theme.colors.surface1 || theme.background)
    border.width: activeFocus ? 2 : 0
    border.color: theme.accent

    property var cardState: ({})
    property bool reduceMotion: false
    readonly property real pressedScale: 0.985
    readonly property bool pressAnimates: !reduceMotion
    readonly property int barMotionMs: reduceMotion ? 0 : 700
    readonly property color secondaryColor: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color tertiaryColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground

    signal clicked()
    signal footClicked()

    function applyBarMotion() {
        barGrow.stop()
        const motionMs = reduceMotion ? 0 : 700
        barGrow.duration = motionMs
        if (motionMs === 0 || !(cardState.today === true))
            barScale.xScale = 1
        else {
            barScale.xScale = 0.001
            barGrow.start()
        }
    }

    scale: cardPress.pressed ? pressedScale : 1
    transformOrigin: Item.Center
    Accessible.role: Accessible.Button
    Accessible.name: cardState.accessibleName || ""

    Behavior on scale {
        enabled: card.pressAnimates
        NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
    }

    onReduceMotionChanged: applyBarMotion()
    onCardStateChanged: applyBarMotion()
    Component.onCompleted: applyBarMotion()

    HoverHandler { id: cardHover }

    MouseArea {
        id: cardPress
        anchors.fill: parent
        z: 0
        cursorShape: Qt.PointingHandCursor
        onClicked: card.clicked()
    }

    NumberAnimation {
        id: barGrow
        target: barScale
        property: "xScale"
        from: 0.001
        to: 1
        duration: 700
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
            objectName: "recordStylesName"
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
                objectName: "recordStylesHeadline"
                text: card.cardState.headline || ""
                color: theme.foreground
                font.pixelSize: 32
                font.family: theme.displayFont
                Layout.alignment: Qt.AlignBottom
            }
            Label {
                objectName: "recordStylesUnit"
                visible: (card.cardState.unit || "").length > 0
                text: card.cardState.unit || ""
                color: card.secondaryColor
                font.pixelSize: 15
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 7
            }
        }

        Label {
            objectName: "recordStylesSub"
            visible: (card.cardState.sub || "").length > 0
            Layout.fillWidth: true
            Layout.topMargin: 2
            text: card.cardState.sub || ""
            wrapMode: Text.Wrap
            color: card.secondaryColor
            font.pixelSize: 13
        }

        Column {
            visible: (card.cardState.examples || []).length > 0
            Layout.fillWidth: true
            Layout.topMargin: 14
            spacing: 8

            Repeater {
                model: card.cardState.examples || []
                delegate: Row {
                    id: example
                    required property var modelData
                    required property int index
                    objectName: "recordStylesExample" + index
                    width: layout.width
                    spacing: 8
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.accessibleName || ""

                    Text {
                        id: exampleMetric
                        visible: false
                        text: example.modelData.text || ""
                        font: exampleText.font
                    }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 4
                        color: theme.colors.surface2 || theme.colors.selection || theme.background
                        Label {
                            anchors.centerIn: parent
                            text: (example.modelData.name || "?").charAt(0)
                            color: theme.foreground
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }

                    Rectangle {
                        radius: 10
                        color: theme.colors.surface2 || theme.colors.selection || theme.background
                        implicitWidth: exampleMetric.implicitWidth + 20
                        implicitHeight: exampleMetric.implicitHeight + 12
                        width: Math.min(implicitWidth, Math.max(40, example.width - 26))
                        height: implicitHeight
                        Label {
                            id: exampleText
                            objectName: "recordStylesExampleText" + example.index
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            anchors.topMargin: 6
                            anchors.bottomMargin: 6
                            text: exampleMetric.text
                            color: theme.foreground
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        Item {
            id: barHost
            visible: card.cardState.today === true && barRepeater.count > 0
            Layout.fillWidth: true
            Layout.topMargin: visible ? 14 : 0
            Layout.preferredHeight: visible ? 10 : 0

            Item {
                id: bar
                objectName: "recordSpaceStylesBar"
                anchors.fill: parent
                transform: Scale {
                    id: barScale
                    objectName: "recordSpaceStylesBarScale"
                    origin.x: 0
                    origin.y: bar.height / 2
                    xScale: 1
                    yScale: 1
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: (card.cardState.bar && card.cardState.bar.accessibleName) || ""

                Row {
                    anchors.fill: parent
                    spacing: 2

                    Repeater {
                        id: barRepeater
                        model: (card.cardState.bar && card.cardState.bar.segments) || []
                        delegate: Rectangle {
                            id: segment
                            required property var modelData
                            required property int index
                            objectName: "recordStylesSegment" + index
                            height: 10
                            topLeftRadius: modelData.radiusLeft
                            bottomLeftRadius: modelData.radiusLeft
                            topRightRadius: modelData.radiusRight
                            bottomRightRadius: modelData.radiusRight
                            color: modelData.color || theme.accent
                            width: {
                                const segments = (card.cardState.bar && card.cardState.bar.segments) || []
                                let total = 0
                                for (let i = 0; i < segments.length; ++i)
                                    total += Math.max(0, segments[i].takes || 0)
                                const gaps = Math.max(0, segments.length - 1) * 2
                                const available = Math.max(0, bar.width - gaps)
                                if (total <= 0 || segments.length === 0)
                                    return 2
                                return Math.max(2, available * Math.max(0, modelData.takes || 0) / total)
                            }
                            ToolTip.text: modelData.tooltip || ""
                            ToolTip.visible: segmentHover.hovered && (modelData.tooltip || "").length > 0
                            HoverHandler { id: segmentHover }
                        }
                    }
                }
            }
        }

        Column {
            visible: (card.cardState.legend || []).length > 0
            Layout.fillWidth: true
            Layout.topMargin: card.cardState.today === true ? 12 : 14
            spacing: 6

            Repeater {
                model: card.cardState.legend || []
                delegate: Item {
                    id: legend
                    required property var modelData
                    required property int index
                    objectName: "recordStylesLegend" + index
                    width: layout.width
                    implicitHeight: 22
                    height: 22
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.accessibleName || ""

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: appRow.left
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            width: 8
                            height: 8
                            radius: 4
                            color: legend.modelData.color || theme.accent
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            objectName: "recordStylesLegendName" + legend.index
                            text: legend.modelData.style || ""
                            color: theme.foreground
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            width: Math.max(20, parent.width - 16 - percentLabel.implicitWidth - 8)
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            id: percentLabel
                            objectName: "recordStylesLegendPercent" + legend.index
                            visible: (legend.modelData.percentLabel || "").length > 0
                            text: legend.modelData.percentLabel || ""
                            color: card.tertiaryColor
                            font.pixelSize: 13
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Row {
                        id: appRow
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: -9

                        Repeater {
                            model: legend.modelData.apps || []
                            delegate: Rectangle {
                                id: appBadge
                                required property var modelData
                                required property int index
                                objectName: "recordStylesApp" + legend.index + "_" + index
                                width: 22
                                height: 22
                                radius: 7
                                color: theme.colors.surface1 || theme.background
                                border.width: 2
                                border.color: theme.colors.surface1 || theme.background
                                Accessible.name: modelData.label || ""
                                ToolTip.text: modelData.label || ""
                                ToolTip.visible: appHover.hovered && (modelData.label || "").length > 0
                                HoverHandler { id: appHover }
                                Label {
                                    anchors.centerIn: parent
                                    text: (appBadge.modelData.label || "?").charAt(0)
                                    color: theme.foreground
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }
            }
        }

        Item { Layout.fillHeight: true; Layout.minimumHeight: 0 }

        Rectangle {
            objectName: "recordStylesFoot"
            visible: (card.cardState.foot || "").length > 0
            Layout.topMargin: visible ? 14 : 0
            Layout.alignment: Qt.AlignLeft
            Layout.preferredWidth: footRow.implicitWidth + 24
            Layout.preferredHeight: visible ? 28 : 0
            radius: 6
            color: footHover.hovered
                   ? (theme.light ? (theme.colors.selection || theme.colors.surface1) : (theme.colors.background || theme.background))
                   : (theme.colors.surface2 || theme.colors.selection || theme.background)
            Accessible.role: Accessible.Button
            Accessible.name: card.cardState.foot || ""

            Row {
                id: footRow
                anchors.centerIn: parent
                Label {
                    objectName: "recordStylesFootText"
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
