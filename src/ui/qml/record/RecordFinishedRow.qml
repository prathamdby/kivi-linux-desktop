import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "Record.Row." + rowId
    implicitWidth: 720
    implicitHeight: Math.max(48, body.implicitHeight + 20)
    radius: Math.min(10, Math.max(0, theme.radius))
    color: selected ? (theme.colors.selection || theme.colors.accentWash || theme.colors.surface2 || theme.background)
                    : (hover.hovered ? (theme.colors.surface1 || theme.background) : "transparent")

    property string rowId: ""
    property string appLabel: ""
    property string iconSource: ""
    property string preview: ""
    property string ask: ""
    property string timeLabel: ""
    property string timeTip: ""
    property bool retried: false
    property string copyText: ""
    property string captureId: ""
    property string badgeKind: ""
    property bool muted: false
    property bool selected: false
    property bool copied: false

    readonly property bool emptyPreview: preview.trim().length === 0
    readonly property bool hasCopy: copyText.trim().length > 0
    readonly property bool showAsk: ask.length > 0
    readonly property string collapsedAsk: collapsePreview(ask)
    readonly property string collapsedPreview: emptyPreview ? "" : collapsePreview(preview)
    readonly property color previewInk: (emptyPreview || muted) ? secondary : theme.foreground
    readonly property string letter: {
        const label = appLabel.trim();
        return label.length === 0 ? "\u00b7" : label.charAt(0).toUpperCase();
    }
    readonly property string iconTip: appLabel.trim().length === 0 ? "Unknown app" : appLabel.trim()
    readonly property string automationName: {
        const parts = [];
        if (appLabel.trim().length > 0)
            parts.push(appLabel.trim());
        if (timeLabel.length > 0)
            parts.push(timeLabel);
        if (retried)
            parts.push("retried");
        if (!emptyPreview)
            parts.push(preview.trim());
        return parts.join(", ");
    }
    readonly property string itemStatus: selected ? "selected" : ""
    readonly property color secondary: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color tertiary: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
    readonly property color accentInk: theme.colors.accentText || theme.accent || theme.foreground

    signal clicked(string id)
    signal copyRequested(string id, string text)
    signal openInHistoryRequested(string id, string captureId)

    function commitClick() {
        root.clicked(root.rowId);
    }

    function collapsePreview(text) {
        const parts = [];
        let current = "";
        const source = text || "";
        for (let i = 0; i < source.length; ++i) {
            const code = source.charCodeAt(i);
            if (source[i] === " " || source[i] === "\t" || source[i] === "\r" || source[i] === "\n"
                    || code === 0x2028 || code === 0x2029) {
                if (current.length > 0) {
                    parts.push(current);
                    current = "";
                }
            } else {
                current += source[i];
            }
        }
        if (current.length > 0)
            parts.push(current);
        return parts.join(" ");
    }

    function hexColor(color) {
        function byte(channel) {
            const n = Math.max(0, Math.min(255, Math.round(channel * 255)));
            const hex = n.toString(16);
            return hex.length < 2 ? "0" + hex : hex;
        }
        return "#" + byte(color.r) + byte(color.g) + byte(color.b);
    }

    function escapeRich(text) {
        return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    Accessible.role: Accessible.ListItem
    Accessible.name: automationName
    Accessible.description: itemStatus

    HoverHandler { id: hover }

    MouseArea {
        id: clickArea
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
                id: iconPlate
                objectName: "recordFinishedIcon"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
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
                    objectName: "recordFinishedBadge"
                    visible: root.badgeKind === "edit"
                    width: 14
                    height: 14
                    radius: 7
                    x: parent.width - 9
                    y: parent.height - 10
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.hairline || theme.colors.selection
                    Accessible.name: "Voice edit"
                    HoverHandler { id: badgeHover }
                    ToolTip.text: "Voice edit"
                    ToolTip.visible: badgeHover.hovered
                    Label {
                        anchors.centerIn: parent
                        text: "\u270e"
                        color: root.secondary
                        font.pixelSize: 9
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
            spacing: 0

            Label {
                objectName: "recordFinishedPreview"
                Layout.fillWidth: true
                textFormat: root.showAsk ? Text.RichText : Text.PlainText
                text: {
                    if (!root.showAsk)
                        return root.emptyPreview ? "No words in this take." : root.preview;
                    const askRun = " \u201c" + root.escapeRich(root.collapsedAsk) + "\u201d";
                    return "<font color=\"" + root.hexColor(root.previewInk) + "\">"
                            + root.escapeRich(root.collapsedPreview) + "</font><font color=\""
                            + root.hexColor(root.secondary) + "\">" + askRun + "</font>";
                }
                color: root.showAsk ? root.previewInk : (root.emptyPreview || root.muted ? root.secondary : theme.foreground)
                font.pixelSize: 14
                font.italic: root.emptyPreview && !root.showAsk
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 3
            }
        }

        Column {
            Layout.minimumWidth: 72
            Layout.alignment: Qt.AlignTop
            spacing: 4

            Label {
                objectName: "recordFinishedTime"
                anchors.right: parent.right
                text: root.timeLabel
                color: root.tertiary
                font.pixelSize: 12
                horizontalAlignment: Text.AlignRight
                HoverHandler { id: timeHover }
                ToolTip.text: root.timeTip
                ToolTip.visible: timeHover.hovered && root.timeTip.length > 0
            }
            Rectangle {
                objectName: "recordFinishedRetried"
                visible: root.retried
                anchors.right: parent.right
                width: retriedLabel.implicitWidth + 12
                height: 18
                radius: 9
                color: theme.colors.accentWash || theme.colors.surface2 || theme.background
                Accessible.name: "Retried"
                Label {
                    id: retriedLabel
                    anchors.centerIn: parent
                    text: "Retried"
                    color: root.accentInk
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
                HoverHandler { id: retriedHover }
                ToolTip.text: "Kivi couldn\u2019t finish this take at first. It was retried and is done now."
                ToolTip.visible: retriedHover.hovered
            }
        }

        Loader {
            Layout.preferredWidth: active ? 28 : 0
            Layout.preferredHeight: active ? 28 : 0
            Layout.alignment: Qt.AlignTop
            active: root.hasCopy
            visible: active
            sourceComponent: Component {
                Button {
                    objectName: "Record.Copy." + root.rowId
                    width: 28
                    height: 28
                    padding: 0
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    flat: true
                    focusPolicy: Qt.TabFocus
                    Accessible.name: "Copy take"
                    ToolTip.text: "Copy  Enter"
                    ToolTip.visible: copyHover.hovered
                    Material.roundedScale: Material.FullScale
                    contentItem: Label {
                        text: root.copied ? "\u2713" : "\u29c9"
                        color: root.copied ? root.accentInk : root.tertiary
                        font.pixelSize: 14
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: 14
                        color: copyHover.hovered ? (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                                                 : "transparent"
                    }
                    HoverHandler { id: copyHover }
                    onClicked: {
                        singleClick.stop();
                        root.clicked(root.rowId);
                        root.copyRequested(root.rowId, root.copyText);
                    }
                }
            }
        }
    }

    Menu {
        id: rowMenu
        objectName: "recordFinishedMenu"

        MenuItem {
            objectName: "CopyMenuItem"
            text: "Copy"
            visible: root.hasCopy
            height: root.hasCopy ? implicitHeight : 0
            onTriggered: root.copyRequested(root.rowId, root.copyText)
        }
        MenuItem {
            objectName: "OpenInHistoryMenuItem"
            text: "Open in History"
            onTriggered: root.openInHistoryRequested(root.rowId, root.captureId)
        }
    }
}
