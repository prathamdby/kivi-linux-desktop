import QtQuick
import QtQuick.Controls
import "HelpState.js" as HelpState

// Sidebar Help control: a ringed question mark with an attention or news dot.
AbstractButton {
    id: root

    property bool microphoneOff: false
    property bool offline: false
    property bool retainsFailedAudio: true
    property bool hasNews: false
    property bool menuOpen: false
    property bool reducedMotion: false

    readonly property var problems: HelpState.problems(microphoneOff, offline)
    readonly property string dotKind: HelpState.dot(problems, hasNews)
    readonly property string accessibleName: HelpState.buttonName(dotKind)

    objectName: "Sidebar.HelpButton"
    implicitWidth: 28
    implicitHeight: 28
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.description: "Ctrl+?"

    ToolTip.visible: hovered && !menuOpen
    ToolTip.delay: 400
    ToolTip.text: "Help  Ctrl+?"

    background: Item {}

    contentItem: Item {
        Rectangle {
            id: fill
            x: 3
            y: 3
            width: 22
            height: 22
            radius: 11
            color: theme.colors.sideRowHover || theme.colors.selection
            opacity: root.hovered || root.down || root.menuOpen ? 1 : 0
            Behavior on opacity {
                enabled: !root.reducedMotion
                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
            }
        }

        Rectangle {
            x: 2.5
            y: 2.5
            width: 23
            height: 23
            radius: 11.5
            color: "transparent"
            border.width: root.activeFocus ? 2 : 1
            border.color: root.activeFocus
                          ? theme.accent
                          : (theme.colors.border1 || theme.colors.border2 || theme.colors.hairline)
        }

        Rectangle {
            objectName: "Sidebar.HelpDotRing"
            visible: root.dotKind !== HelpState.DotNone
            x: 15
            y: 1
            width: 12
            height: 12
            radius: 6
            color: theme.colors.sideBackground || theme.background
        }

        Rectangle {
            objectName: "Sidebar.HelpDot"
            visible: root.dotKind !== HelpState.DotNone
            x: 17
            y: 3
            width: 8
            height: 8
            radius: 4
            color: root.dotKind === HelpState.DotAttention ? "#FC5130" : "#30BCED"
        }

        Text {
            objectName: "Sidebar.HelpMark"
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 2
            text: "?"
            color: root.hovered || root.down || root.menuOpen
                   ? (theme.colors.sideText || theme.foreground)
                   : (theme.colors.sideSecondary || theme.colors.inkSecondary || theme.colors.muted)
            font.family: "Petrona"
            font.weight: Font.DemiBold
            font.pixelSize: 16
        }
    }
}
