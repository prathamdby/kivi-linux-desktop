import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

// The popover's button: no fill until hovered, an accent edge for keyboard focus.
T.Button {
    id: control

    property color ink: theme.foreground
    // Plain buttons are bare text; framed ones keep a surface and a hairline.
    property bool plain: false
    property bool framed: false
    property string tip: ""

    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Math.max(plain ? 0 : 28, implicitContentHeight + topPadding + bottomPadding)
    leftPadding: plain ? 0 : 9
    rightPadding: plain ? 0 : 9
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    opacity: !enabled ? 0.45 : down ? 0.8 : 1
    font.family: theme.readingFont
    font.pixelSize: 13
    font.weight: Font.DemiBold
    Accessible.name: text
    Accessible.description: tip
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.text: tip
    ToolTip.delay: 500
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.ink
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: 8
        color: !control.plain && control.hovered ? theme.colors.accentWash
               : control.framed ? theme.colors.surface1 : "transparent"
        border.width: 1
        border.color: control.visualFocus ? theme.accent
                      : control.framed ? theme.colors.hairline : "transparent"
    }
}
