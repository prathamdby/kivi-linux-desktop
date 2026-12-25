import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "Record.Row." + rowId
    implicitWidth: 720
    implicitHeight: Math.max(56, body.implicitHeight + 20)
    radius: Math.min(10, Math.max(0, theme.radius))
    color: {
        if (selected)
            return theme.colors.selection || theme.colors.accentWash || theme.colors.surface2 || theme.background;
        if (showBusy)
            return theme.colors.surface1 || theme.background;
        return Qt.rgba(danger.r, danger.g, danger.b, 15 / 255);
    }

    property string rowId: ""
    property string appLabel: ""
    property string iconSource: ""
    property string title: ""
    property string line: ""
    property string timeLabel: ""
    property string savedText: ""
    property string captureId: ""
    property string chip: ""
    property bool busy: false
    property bool showRetry: true
    property bool showClear: true
    property bool retryAllRunning: false
    property bool selected: false
    property bool copied: false

    readonly property string chipText: chip.length > 0 ? chip : (busy ? "Retrying" : "")
    readonly property bool showBusy: chipText.length > 0
    readonly property bool retryVisible: showRetry && !retryAllRunning && !showBusy
    readonly property bool clearVisible: showClear && !showBusy
    readonly property bool hasSaved: savedText.trim().length > 0
    readonly property string displayedTime: copied ? "Copied" : timeLabel
    readonly property string letter: {
        const label = appLabel.trim();
        return label.length === 0 ? "\u00b7" : label.charAt(0).toUpperCase();
    }
    readonly property string iconTip: appLabel.trim().length === 0 ? "Unknown app" : appLabel.trim()
    readonly property string automationName: title + " " + line + ", " + timeLabel
    readonly property string itemStatus: selected ? "selected" : ""
    readonly property color danger: theme.colors.danger || theme.colors.red || theme.accent
    readonly property color secondary: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color tertiary: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
    readonly property color accentInk: theme.colors.accentText || theme.accent || theme.foreground

    signal clicked(string id)
    signal copyRequested(string id, string text)
    signal openInHistoryRequested(string id, string captureId)
    signal retryRequested(string id)
    signal clearRequested(string id)

    function commitClick() {
        root.clicked(root.rowId);
        if (root.hasSaved)
            root.copyRequested(root.rowId, root.savedText);
    }

    Accessible.role: Accessible.ListItem
    Accessible.name: automationName
    Accessible.description: itemStatus

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: function(mouse) {
            if (mouse.button === Qt.RightButton) {
                singleClick.stop();
                rowMenu.popup(root, mouse.x, mouse.y);
                return;
            }
            if (mouse.button !== Qt.LeftButton)
                return;
            if (singleClick.running) {
                singleClick.stop();
                root.openInHistoryRequested(root.rowId, root.captureId);
            } else {
                singleClick.restart();
            }
        }
    }

    Timer {
        id: singleClick
        interval: 400
        onTriggered: root.commitClick()
    }

    RowLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        spacing: 14

        Item {
            Layout.preferredWidth: 28
            Layout.preferredHeight: 28
            Layout.alignment: Qt.AlignTop

            Rectangle {
                objectName: "recordUnfinishedIcon"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24
                height: 24
                radius: 6
                color: theme.colors.surface2 || theme.colors.surface1 || theme.background

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: root.iconSource.length > 0
                    source: root.iconSource
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    anchors.centerIn: parent
                    visible: root.iconSource.length === 0
                    text: root.letter
                    color: root.secondary
                    font.pixelSize: 12
                }
                Rectangle {
                    objectName: "recordUnfinishedBadge"
                    width: 14
                    height: 14
                    radius: 7
                    x: parent.width - 9
                    y: parent.height - 10
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: root.danger
                    Accessible.name: "Couldn\u2019t finish"
                    HoverHandler { id: badgeHover }
                    ToolTip.text: "Couldn\u2019t finish"
                    ToolTip.visible: badgeHover.hovered
                    Label {
                        anchors.centerIn: parent
                        text: "!"
                        color: root.danger
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        Accessible.ignored: true
                    }
                }
                HoverHandler { id: iconHover }
                ToolTip.text: root.iconTip
                ToolTip.visible: iconHover.hovered && !badgeHover.hovered
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 2

            Label {
                objectName: "recordUnfinishedTitle"
                Layout.fillWidth: true
                text: root.title
                color: theme.foreground
                font.pixelSize: 14
                font.weight: Font.Medium
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            Label {
                objectName: "recordUnfinishedLine"
                Layout.fillWidth: true
                text: root.line
                color: root.secondary
                font.pixelSize: 13
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }

        Label {
            objectName: "recordUnfinishedTime"
            Layout.minimumWidth: 72
            Layout.alignment: Qt.AlignTop
            text: root.displayedTime
            color: root.copied ? root.accentInk : root.tertiary
            font.pixelSize: 12
            horizontalAlignment: Text.AlignRight
        }

        Row {
            Layout.alignment: Qt.AlignTop
            spacing: 4

            Row {
                objectName: "recordUnfinishedBusy"
                visible: root.showBusy
                height: 28
                spacing: 0
                BusyIndicator {
                    width: 14
                    height: 14
                    padding: 0
                    anchors.verticalCenter: parent.verticalCenter
                    running: root.showBusy
                }
                Label {
                    objectName: "recordUnfinishedChip"
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 8
                    rightPadding: 8
                    text: root.chipText
                    color: root.secondary
                    font.pixelSize: 13
                }
            }

            Button {
                objectName: "Record.Retry." + root.rowId
                visible: root.retryVisible
                height: 28
                padding: 8
                topPadding: 0
                bottomPadding: 0
                leftPadding: 10
                rightPadding: 12
                topInset: 0
                bottomInset: 0
                flat: true
                focusPolicy: Qt.TabFocus
                text: "Retry"
                Accessible.name: "Retry this take"
                ToolTip.text: "Retry this take"
                ToolTip.visible: retryHover.hovered
                Material.roundedScale: theme.radius
                contentItem: Label {
                    text: "\u21bb  Retry"
                    color: theme.accentForeground || "#ffffff"
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: Math.min(8, Math.max(0, theme.radius))
                    color: theme.accent || theme.colors.accent
                }
                HoverHandler { id: retryHover }
                onClicked: {
                    singleClick.stop();
                    root.retryRequested(root.rowId);
                }
                Keys.onReleased: function(event) {
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !pressed) {
                        clicked();
                        event.accepted = true;
                    }
                }
            }

            Button {
                objectName: "Record.Clear." + root.rowId
                visible: root.clearVisible
                width: 28
                height: 28
                padding: 0
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                flat: true
                focusPolicy: Qt.TabFocus
                Accessible.name: "Clear this take"
                ToolTip.text: "Clear"
                ToolTip.visible: clearHover.hovered
                Material.roundedScale: Material.FullScale
                contentItem: Label {
                    text: "\u2715"
                    color: clearHover.hovered ? theme.foreground : root.tertiary
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 14
                    color: clearHover.hovered ? (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                                              : "transparent"
                }
                HoverHandler { id: clearHover }
                onClicked: {
                    singleClick.stop();
                    root.clearRequested(root.rowId);
                }
            }
        }
    }

    Menu {
        id: rowMenu
        objectName: "recordUnfinishedMenu"

        MenuItem {
            objectName: "CopyWhatWasSavedMenuItem"
            text: "Copy what was saved"
            visible: root.hasSaved
            height: root.hasSaved ? implicitHeight : 0
            onTriggered: root.copyRequested(root.rowId, root.savedText)
        }
        MenuItem {
            objectName: "OpenInHistoryMenuItem"
            text: "Open in History"
            onTriggered: root.openInHistoryRequested(root.rowId, root.captureId)
        }
    }
}
