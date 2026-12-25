import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "historyEmptyState"
    implicitWidth: 640
    implicitHeight: content.implicitHeight + 56
    radius: Math.min(16, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.background
    border.width: state.isFirstRun ? 1 : 0
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

    property var state: ({})
    readonly property string kind: state.kind || ""
    readonly property string title: state.title || ""
    readonly property string subtitle: state.subtitle || ""
    readonly property string body: state.body || ""
    readonly property string primaryLabel: state.primaryLabel || ""
    readonly property bool showsGlyph: state.showsGlyph === true
    readonly property bool showsClear: state.showsClear === true
    readonly property bool showsRetry: state.showsRetry === true
    readonly property bool isFirstRun: state.isFirstRun === true

    signal clearRequested()
    signal retryRequested()
    signal tryFirstTakeRequested()

    Accessible.role: Accessible.StaticText
    Accessible.name: title

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 24
        spacing: 10

        Label {
            objectName: "historyEmptyGlyph"
            visible: root.showsGlyph
            Layout.alignment: Qt.AlignHCenter
            text: "⌕"
            color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
            font.pixelSize: 28
        }
        Label {
            objectName: "historyEmptyTitle"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: root.title
            color: theme.foreground
            font.pixelSize: 18
            font.family: theme.displayFont
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "historyEmptySubtitle"
            Layout.fillWidth: true
            visible: root.subtitle.length > 0
            horizontalAlignment: Text.AlignHCenter
            text: root.subtitle
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "historyEmptyBody"
            Layout.fillWidth: true
            visible: root.body.length > 0
            horizontalAlignment: Text.AlignHCenter
            text: root.body
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Button {
            objectName: "historyEmptyPrimary"
            visible: root.isFirstRun
            Layout.alignment: Qt.AlignHCenter
            implicitHeight: 36
            text: root.primaryLabel
            Accessible.name: root.primaryLabel
            Material.roundedScale: theme.radius
            onClicked: root.tryFirstTakeRequested()
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 8
            Button {
                objectName: "historyEmptyClear"
                visible: root.showsClear
                implicitHeight: 34
                flat: true
                text: "Clear filters"
                Accessible.name: "Clear filters"
                Material.roundedScale: theme.radius
                onClicked: root.clearRequested()
            }
            Button {
                objectName: "historyEmptyRetry"
                visible: root.showsRetry
                implicitHeight: 34
                text: "Retry"
                Accessible.name: "Retry"
                Material.roundedScale: theme.radius
                onClicked: root.retryRequested()
            }
        }
    }
}
