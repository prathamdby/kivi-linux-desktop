import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Shapes

Item {
    id: row
    objectName: "recordSpaceFixRow"
    implicitWidth: line.implicitWidth
    implicitHeight: Math.max(20, line.implicitHeight)
    height: implicitHeight

    property string heard: ""
    property string written: ""
    property string tip: ""
    property int spacing: 6
    property string accessibleName: ""

    readonly property string spokenName: accessibleName.length > 0
                                          ? accessibleName
                                          : (heard.length === 0 ? written : ("Kivi heard " + heard + " and writes " + written))
    readonly property real reservedWidth: heard.length > 0 ? spacing * 2 + 22 : 0
    readonly property real slotBudget: Math.max(0, width)
    readonly property real writtenShare: Math.max(0, Math.min(rightText.implicitWidth, slotBudget - reservedWidth))
    readonly property real heardShare: heard.length > 0
                                       ? Math.max(0, Math.min(heardText.implicitWidth,
                                                              slotBudget - reservedWidth - writtenShare))
                                       : 0
    readonly property color dangerColor: theme.colors.danger || theme.colors.red
    readonly property color secondaryColor: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color accentInk: theme.colors.accentText || theme.accent

    Accessible.role: Accessible.StaticText
    Accessible.name: spokenName
    ToolTip.text: tip
    ToolTip.delay: 400
    ToolTip.visible: tip.length > 0 && tipHover.hovered

    HoverHandler { id: tipHover }

    Row {
        id: line
        anchors.verticalCenter: parent.verticalCenter
        spacing: row.spacing

        Item {
            visible: row.heard.length > 0
            implicitWidth: row.heardShare
            implicitHeight: Math.max(20, heardText.implicitHeight)
            width: row.heardShare
            height: implicitHeight

            Label {
                id: heardText
                objectName: "recordSpaceFixHeard"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                text: row.heard
                color: row.secondaryColor
                font.pixelSize: 15
                elide: Text.ElideRight
            }

            Rectangle {
                objectName: "recordSpaceFixStrike"
                visible: row.heard.length > 0
                width: heardText.width
                height: 1
                anchors.verticalCenter: heardText.verticalCenter
                anchors.verticalCenterOffset: 1
                color: row.dangerColor
            }
        }

        Shape {
            objectName: "recordSpaceFixArrow"
            visible: row.heard.length > 0
            width: 22
            height: 12
            ShapePath {
                strokeColor: row.accentInk
                strokeWidth: 1.6
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 1
                startY: 6
                PathLine { x: 21; y: 6 }
            }
            ShapePath {
                strokeColor: row.accentInk
                strokeWidth: 1.6
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 16
                startY: 1.5
                PathLine { x: 21; y: 6 }
                PathLine { x: 16; y: 10.5 }
            }
        }

        Label {
            id: rightText
            objectName: "recordSpaceFixRight"
            width: row.writtenShare
            text: row.written
            color: theme.foreground
            font.pixelSize: 15
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
    }
}
