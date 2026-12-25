import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: emptyState
    objectName: "dictionaryEmptyState"
    implicitWidth: 420
    implicitHeight: content.implicitHeight

    property string title: ""
    property string subtitle: ""
    property string actionLabel: ""
    property string action: ""
    property bool visibleState: true

    signal actionTriggered(string action)

    visible: visibleState

    ColumnLayout {
        id: content
        anchors.fill: parent
        spacing: 10

        Label {
            objectName: "dictionaryEmptyTitle"
            Layout.fillWidth: true
            text: emptyState.title
            color: theme.foreground
            font.pixelSize: 20
            font.family: theme.displayFont
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "dictionaryEmptySubtitle"
            Layout.fillWidth: true
            visible: text.length > 0
            text: emptyState.subtitle
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
        Button {
            objectName: "dictionaryEmptyAction"
            Layout.alignment: Qt.AlignHCenter
            visible: emptyState.actionLabel.length > 0
            text: emptyState.actionLabel
            flat: true
            implicitHeight: 36
            Material.roundedScale: theme.radius
            Accessible.name: text
            onClicked: emptyState.actionTriggered(emptyState.action)
        }
    }
}
