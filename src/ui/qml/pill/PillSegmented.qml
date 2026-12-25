import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    property var options: []
    property string value: ""
    property string accessibleName: ""
    signal activated(string value)

    implicitWidth: row.implicitWidth
    implicitHeight: 36
    radius: Math.min(8, Math.max(0, theme.radius))
    color: theme.colors.surface2 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
    Accessible.name: root.accessibleName

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 2

        Repeater {
            model: root.options
            delegate: Button {
                id: segment
                required property var modelData
                readonly property bool selected: modelData.value === root.value
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 96
                text: modelData.label
                flat: true
                topInset: 0
                bottomInset: 0
                focusPolicy: Qt.StrongFocus
                Material.roundedScale: Math.min(6, theme.radius)
                background: Rectangle {
                    radius: Math.min(6, Math.max(0, theme.radius))
                    color: segment.selected ? theme.accent
                           : segment.hovered ? (theme.colors.sideRowHover || theme.colors.surface1 || "transparent")
                                             : "transparent"
                }
                contentItem: Label {
                    text: segment.text
                    font: segment.font
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: segment.selected
                           ? (theme.accentForeground || theme.background)
                           : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                }
                onClicked: {
                    if (modelData.value !== root.value)
                        root.activated(modelData.value);
                }
                Accessible.name: modelData.label
                Accessible.role: Accessible.RadioButton
                Accessible.checkable: true
                Accessible.checked: selected
            }
        }
    }
}
