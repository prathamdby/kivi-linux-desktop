import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Compact 28 px button used by the Home sections: primary, ghost, fill and
// overlay variants match the Windows KitSmall* buttons.
Item {
    id: root

    property string text: ""
    property string leadingIcon: ""
    property string trailingIcon: ""
    property bool primary: false
    property bool ghost: false
    property bool overlay: false
    property string accessibleName: text
    property string accessibleDescription: ""
    property string tooltipText: ""
    property real iconSize: 15

    signal clicked()

    readonly property bool hovered: hoverArea.hovered
    readonly property color textColor: !enabled
                                         ? (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                                         : primary ? (theme.accentForeground || theme.background)
                                         : ghost ? (hovered ? baseInk : secondaryInk)
                                         : baseInk
    readonly property color baseInk: theme.colors.foreground || theme.foreground
    readonly property color secondaryInk: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color fillColor: primary
                                       ? (hovered ? Qt.darker(theme.accent, 1.08) : theme.accent)
                                       : ghost ? (hovered ? (theme.colors.surface2 || theme.colors.selection || theme.background)
                                                          : "transparent")
                                       : overlay ? (hovered ? (theme.colors.border1 || theme.colors.selection || theme.background)
                                                            : (theme.light ? (theme.colors.selection || "#E2DCCF")
                                                                           : (theme.colors.sideRowSelected || theme.colors.surface2 || "#262626")))
                                       : (hovered ? (theme.colors.surface2 || theme.colors.sideRowSelected || theme.background)
                                                  : (theme.colors.surface1 || theme.background))

    implicitWidth: contentRow.implicitWidth + (text.length > 0 ? 20 : 12)
    implicitHeight: 28
    opacity: enabled ? 1 : 0.55

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: root.fillColor
        border.width: root.overlay ? 1 : 0
        border.color: theme.colors.hairline || theme.colors.border1 || "transparent"
    }

    RowLayout {
        id: contentRow
        anchors.centerIn: parent
        spacing: 0
        visible: root.text.length > 0 || root.leadingIcon.length > 0 || root.trailingIcon.length > 0

        RecordIcon {
            visible: root.leadingIcon.length > 0
            name: root.leadingIcon
            size: root.iconSize
            color: root.textColor
            Layout.alignment: Qt.AlignVCenter
        }
        Text {
            visible: root.text.length > 0
            text: root.text
            color: root.textColor
            font.pixelSize: 15
            font.weight: Font.DemiBold
            font.family: theme.displayFont
            Layout.leftMargin: root.leadingIcon.length > 0 ? 7 : 0
            verticalAlignment: Text.AlignVCenter
        }
        RecordIcon {
            visible: root.trailingIcon.length > 0
            name: root.trailingIcon
            size: 14
            color: root.textColor
            Layout.leftMargin: 4
            Layout.alignment: Qt.AlignVCenter
        }
    }

    HoverHandler {
        id: hoverArea
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled
        onClicked: root.clicked()
    }

    ToolTip.text: root.tooltipText
    ToolTip.visible: hoverArea.hovered && root.tooltipText.length > 0
    ToolTip.delay: 400

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.description: accessibleDescription
    Accessible.onPressAction: if (root.enabled) root.clicked()
}
