import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "shortcutsToolbar"
    implicitHeight: 78
    implicitWidth: 720

    property string query: ""
    property int matchCount: -1
    property int activeCount: 0
    property int activeLimit: 500
    property bool showAdd: true
    property bool showSearch: true
    readonly property bool atLimit: activeCount >= activeLimit
    function grouped(n) {
        return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
    }
    readonly property string addTooltip: atLimit
        ? "You have " + grouped(activeLimit) + " shortcuts, the most Kivi keeps. Delete one to add another."
        : "Add shortcut"
    signal queryEdited(string text)
    signal addRequested()

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: 8
        spacing: 12

        ColumnLayout {
            visible: root.showSearch
            Layout.fillWidth: true
            Layout.preferredWidth: 420
            spacing: 4
            Label {
                objectName: "shortcutsSearchLabel"
                visible: searchField.length > 0
                text: "Search shortcuts"
                color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                font.pixelSize: 12
                Layout.leftMargin: 12
                Layout.rightMargin: 12
            }
            TextField {
                id: searchField
                objectName: "shortcutsSearch"
                Layout.fillWidth: true
                implicitHeight: 42
                placeholderText: "Search shortcuts"
                placeholderTextColor: length > 0
                                       ? "transparent"
                                       : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                text: root.query
                selectByMouse: true
                Accessible.name: "Search shortcuts"
                topInset: 0
                bottomInset: 0
                topPadding: 8
                bottomPadding: 8
                leftPadding: 18
                rightPadding: 18
                font.pixelSize: 14
                color: theme.foreground
                onTextEdited: root.queryEdited(text)
                background: Rectangle {
                    radius: Math.min(20, Math.max(0, theme.radius))
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: searchField.activeFocus
                                  ? theme.accent
                                  : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                }
            }
        }

        Label {
            objectName: "shortcutsMatchCount"
            visible: root.query.trim().length > 0 && root.matchCount > 0
            text: root.grouped(root.matchCount) + (root.matchCount === 1 ? " shortcut" : " shortcuts")
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
        }

        Item { Layout.fillWidth: true }

        Button {
            objectName: "shortcutsAddButton"
            visible: root.showAdd
            implicitHeight: 40
            implicitWidth: Math.max(132, addLabel.implicitWidth + 32)
            enabled: !root.atLimit
            text: "Add shortcut"
            Accessible.name: "Add shortcut"
            Accessible.description: root.addTooltip
            ToolTip.text: root.addTooltip
            ToolTip.visible: hoverAdd.hovered
            Material.roundedScale: theme.radius
            HoverHandler { id: hoverAdd }
            contentItem: Label {
                id: addLabel
                text: "＋  " + parent.text
                color: parent.enabled ? (theme.accentForeground || theme.background)
                                       : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                font.pixelSize: 14
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                radius: Math.min(10, Math.max(0, theme.radius))
                color: parent.enabled ? (theme.accent || theme.colors.accent)
                                      : (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                border.width: parent.enabled ? 0 : 1
                border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
            }
            onClicked: root.addRequested()
        }
    }
}
