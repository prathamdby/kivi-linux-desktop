import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "historyRow"
    implicitWidth: 760
    implicitHeight: 102
    radius: Math.min(10, Math.max(0, theme.radius))
    color: selected ? (theme.colors.accentWash || theme.colors.surface2 || theme.colors.surface1 || theme.background)
                    : (hover.hovered ? (theme.colors.surface1 || theme.background) : "transparent")

    property string takeId: ""
    property string appLabel: ""
    property string letterText: ""
    property string timeLabel: ""
    property string badgeKind: ""
    property string badgeHelp: ""
    property bool retried: false
    property string rowText: ""
    property string displayText: ""
    property var highlightTerms: []
    property string quotedAsk: ""
    property bool muted: false
    property string failedMessage: ""
    property bool isFailed: false
    property bool retrying: false
    property bool showsFailedLine: false
    property bool showsRetryButton: false
    property bool offersCopy: false
    property bool hasOriginal: false
    property bool canDownload: false
    property bool copied: false
    property string copyError: ""
    property bool selected: false
    property bool reduceMotion: false
    readonly property string automationName: {
        const parts = [];
        if (appLabel.length > 0) parts.push(appLabel);
        if (timeLabel.length > 0) parts.push(timeLabel);
        if (retried) parts.push("retried");
        if (showsFailedLine) parts.push(failedMessage);
        else if (rowText.length > 0) parts.push(rowText.split("\n")[0]);
        return parts.join(", ");
    }
    readonly property bool reportAvailable: !isFailed
    readonly property color dangerColor: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent
    readonly property color secondaryColor: theme.colors.inkSecondary || theme.colors.muted || theme.foreground

    signal clicked(string id)
    signal retryRequested(string id)
    signal copyRequested(string id)
    signal copyOriginalRequested(string id)
    signal downloadRequested(string id)
    signal reportRequested(string id)
    signal deleteRequested(string id)

    function escapeHtml(value) {
        return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    function markedText(value) {
        const text = String(value);
        const folded = text.toLowerCase().replace(/[\u2018\u2019]/g, "'");
        const marked = new Array(text.length).fill(false);
        for (let t = 0; t < highlightTerms.length; ++t) {
            const term = String(highlightTerms[t]).toLowerCase();
            if (term.length === 0)
                continue;
            for (let at = folded.indexOf(term); at >= 0; at = folded.indexOf(term, at + term.length))
                marked.fill(true, at, at + term.length);
        }
        let html = "";
        let start = 0;
        for (let i = 1; i <= text.length; ++i) {
            if (i < text.length && marked[i] === marked[start])
                continue;
            const piece = escapeHtml(text.substring(start, i)).replace(/\n/g, "<br>");
            html += marked[start] ? "<b>" + piece + "</b>" : piece;
            start = i;
        }
        return html;
    }

    function openMenu(x, y) {
        rowMenu.x = x;
        rowMenu.y = y;
        rowMenu.open();
    }

    Accessible.role: Accessible.Button
    Accessible.name: automationName
    Accessible.description: badgeHelp

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            root.openMenu(72, root.height / 2);
            event.accepted = true;
        }
    }

    HoverHandler { id: hover }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: function(mouse) {
            if (mouse.button === Qt.RightButton)
                root.openMenu(mouse.x, mouse.y);
            else
                root.clicked(root.takeId);
        }
    }

    Item {
        id: markColumn
        x: 10
        y: 12
        width: 60
        height: 78

        Rectangle {
            id: appMark
            objectName: "historyRowMark"
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: 28
            height: 28
            radius: 7
            color: theme.colors.surface2 || theme.colors.surface1 || theme.background

            Label {
                anchors.centerIn: parent
                text: root.letterText.length > 0 ? root.letterText : "?"
                color: root.secondaryColor
                font.pixelSize: 13
            }

            Rectangle {
                objectName: "historyRowBadge"
                visible: root.badgeKind.length > 0
                width: 18
                height: 18
                radius: 9
                x: parent.width - 13
                y: parent.height - 14
                color: theme.colors.surface1 || theme.background
                border.width: 1
                border.color: root.badgeKind === "failed" ? root.dangerColor
                                                          : (theme.colors.hairline || theme.colors.selection)
                Accessible.name: root.badgeHelp
                Label {
                    anchors.centerIn: parent
                    text: root.badgeKind === "failed" ? "!" : (root.badgeKind === "edit" ? "✎" : "✦")
                    color: root.badgeKind === "failed" ? root.dangerColor : root.secondaryColor
                    font.pixelSize: 11
                }
            }

            HoverHandler { id: markHover }
            ToolTip.text: root.badgeHelp
            ToolTip.visible: markHover.hovered && root.badgeHelp.length > 0
        }

        Rectangle {
            objectName: "historyRowRetriedPill"
            visible: root.retried
            anchors.horizontalCenter: parent.horizontalCenter
            y: 34
            width: retriedLabel.implicitWidth + 12
            height: 18
            radius: 9
            color: theme.colors.accentWash || theme.colors.surface2 || theme.background
            Accessible.name: "Retried"
            Label {
                id: retriedLabel
                anchors.centerIn: parent
                text: "Retried"
                color: theme.colors.accentText || theme.foreground
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            HoverHandler { id: retriedHover }
            ToolTip.text: "Kivi couldn’t finish this take at first. It was retried and is done now."
            ToolTip.visible: retriedHover.hovered
        }

        Label {
            objectName: "historyRowTime"
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            height: 26
            verticalAlignment: Text.AlignVCenter
            text: root.timeLabel
            color: root.secondaryColor
            font.pixelSize: 13
        }
    }

    Column {
        x: 82
        y: 12
        width: Math.max(0, root.width - 82 - 58)
        height: 78
        clip: true

        Text {
            objectName: "historyRowText"
            width: parent.width
            visible: !root.isFailed
            textFormat: Text.StyledText
            text: root.markedText(root.showsFailedLine ? root.displayText
                                                       : (root.rowText.length > 0 ? root.rowText : root.displayText))
            color: root.muted ? root.secondaryColor : theme.foreground
            font.pixelSize: 17
            lineHeight: 26
            lineHeightMode: Text.FixedHeight
            wrapMode: root.showsFailedLine ? Text.NoWrap : Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: root.showsFailedLine ? 1 : (root.quotedAsk.length > 0 ? 2 : 3)
        }

        Label {
            objectName: "historyRowAsk"
            width: parent.width
            height: 26
            visible: root.quotedAsk.length > 0
            verticalAlignment: Text.AlignVCenter
            text: root.quotedAsk
            color: root.secondaryColor
            font.pixelSize: 17
            elide: Text.ElideRight
        }

        Row {
            visible: root.showsFailedLine
            spacing: 8

            BusyIndicator {
                width: 14
                height: 14
                padding: 0
                anchors.verticalCenter: parent.verticalCenter
                visible: root.retrying
                running: root.retrying && !root.reduceMotion
            }
            Label {
                objectName: "historyRowFailedMessage"
                width: Math.min(implicitWidth, Math.max(0, root.width - 82 - 58 - 110))
                anchors.verticalCenter: parent.verticalCenter
                text: root.failedMessage
                color: root.secondaryColor
                font.pixelSize: 17
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Button {
                objectName: "historyRowRetryButton"
                visible: root.showsRetryButton
                anchors.verticalCenter: parent.verticalCenter
                height: 26
                topInset: 0
                bottomInset: 0
                topPadding: 0
                bottomPadding: 0
                flat: true
                text: "Retry"
                Accessible.name: "Retry"
                Material.roundedScale: theme.radius
                onClicked: root.retryRequested(root.takeId)
            }
        }

        Label {
            objectName: "historyRowCopyError"
            width: parent.width
            visible: root.copyError.length > 0
            text: root.copyError
            color: root.dangerColor
            font.pixelSize: 12
        }
    }

    Button {
        objectName: "historyRowCopyButton"
        visible: root.offersCopy
        x: root.width - width - 10
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        padding: 0
        topInset: 0
        bottomInset: 0
        flat: true
        Accessible.name: "Copy"
        Material.roundedScale: Material.FullScale
        contentItem: Label {
            text: root.copied ? "✓" : "⧉"
            color: root.copied ? (theme.colors.accentText || theme.accent) : root.secondaryColor
            font.pixelSize: 14
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        onClicked: root.copyRequested(root.takeId)
    }

    Menu {
        id: rowMenu
        objectName: "historyRowMenuPopup"
        width: 240

        component RowAction: MenuItem {
            property bool offered: true
            visible: offered
            height: offered ? implicitHeight : 0
        }

        RowAction {
            objectName: "historyMenuCopy"
            offered: root.offersCopy
            text: "Copy"
            onTriggered: root.copyRequested(root.takeId)
        }
        RowAction {
            objectName: "historyMenuCopyOriginal"
            offered: !root.isFailed && root.hasOriginal
            text: "Copy original"
            onTriggered: root.copyOriginalRequested(root.takeId)
        }
        RowAction {
            objectName: "historyMenuRetry"
            offered: root.showsRetryButton
            text: "Retry"
            onTriggered: root.retryRequested(root.takeId)
        }
        RowAction {
            objectName: "historyMenuOpen"
            text: "Open"
            onTriggered: root.clicked(root.takeId)
        }
        RowAction {
            objectName: "historyMenuReport"
            offered: root.reportAvailable
            text: "Report a mistake…"
            onTriggered: root.reportRequested(root.takeId)
        }
        MenuSeparator {}
        RowAction {
            objectName: "historyMenuDelete"
            text: "Delete"
            onTriggered: root.deleteRequested(root.takeId)
        }
    }
}
