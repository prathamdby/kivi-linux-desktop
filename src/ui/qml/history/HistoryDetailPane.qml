import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "historyDetailPane"
    implicitWidth: 540
    implicitHeight: content.implicitHeight + 40
    radius: Math.min(16, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.hairline || theme.colors.selection

    property var detail: ({})
    property bool reduceMotion: false
    property bool justCopied: false
    property bool hasPrevious: true
    property bool hasNext: true

    readonly property string appLabel: detail.appLabel || ""
    readonly property string letterText: detail.letterText || ""
    readonly property string metadataLine: detail.metadataLine || ""
    readonly property bool retried: detail.retried === true
    readonly property bool isConversation: detail.isConversation === true
    readonly property bool isMuted: detail.isMuted === true
    readonly property string quotedAsk: detail.quotedAsk || ""
    readonly property string replyText: detail.replyText || ""
    readonly property string outcomeText: detail.outcomeText || ""
    readonly property bool isFailed: detail.isFailed === true && !isConversation
    readonly property bool isUnfinished: detail.isUnfinished === true && !isConversation
    readonly property bool hasText: detail.hasText === true
    readonly property bool hasOriginal: detail.hasOriginal === true
    readonly property string originalNote: detail.originalNote || ""
    readonly property bool showOriginal: detail.showOriginal === true
    readonly property string displayText: detail.displayText || ""
    readonly property double textSize: detail.textSize || 20
    readonly property double textLineHeight: detail.textLineHeight || 29
    readonly property string failureTitle: detail.failureTitle || ""
    readonly property string failureMessage: detail.failureMessage || ""
    readonly property bool retryAvailable: detail.retryAvailable === true
    readonly property bool retryInFlight: detail.retryInFlight === true
    readonly property string retryProgress: retryInFlight ? (detail.retryStatus || "Retrying · sending your recording…") : ""
    readonly property string inlineNote: detail.inlineNote || ""
    readonly property bool downloadAvailable: detail.downloadAvailable === true
    readonly property string kind: detail.kind || "dictation"
    readonly property string downloadLabel: detail.downloadLabel || "Download audio"
    readonly property string downloadDescription: detail.downloadDescription || "Save the kept recording as a WAV file"
    readonly property bool reportAvailable: detail.reportAvailable === true
    readonly property bool copyOriginalAvailable: detail.copyOriginalAvailable === true
    readonly property color secondaryColor: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color dangerColor: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent

    signal closeRequested()
    signal copyRequested(bool original)
    signal retryRequested()
    signal downloadRequested()
    signal reportRequested()
    signal deleteRequested()
    signal stepPrevious()
    signal stepNext()
    signal modeChanged(bool original)
    signal copyFinalRequested()
    signal copyOriginalRequested()

    property bool pageKeysBlocked: false
    property bool listFocused: false
    property int keyEpoch: 0

    function findNamed(item, name) {
        if (!item)
            return null;
        if (item.objectName === name)
            return item;
        const kids = item.children;
        for (let i = 0; kids && i < kids.length; ++i) {
            const found = findNamed(kids[i], name);
            if (found)
                return found;
        }
        return null;
    }

    function filterMenuOpen() {
        const win = root.Window.window;
        if (!win || !win.contentItem)
            return false;
        const state = findNamed(win.contentItem, "historyFilterMenuState");
        return state !== null && state.open === true;
    }

    readonly property bool pageKeysArmed: keyEpoch >= 0 && visible && !pageKeysBlocked && !listFocused
                                           && !sheetMenu.opened && !filterMenuOpen()

    function syncPageKeys() {
        const win = root.Window.window;
        let cursor = win ? win.activeFocusItem : null;
        let blocked = false;
        let inList = false;
        while (cursor) {
            if (cursor instanceof TextInput || cursor instanceof TextEdit)
                blocked = true;
            if (cursor.objectName === "historyList")
                inList = true;
            cursor = cursor.parent;
        }
        pageKeysBlocked = blocked;
        listFocused = inList;
    }

    function handlePageKey(key) {
        syncPageKeys();
        if (!visible || sheetMenu.opened || filterMenuOpen())
            return false;
        if (key === Qt.Key_Escape) {
            closeRequested();
            return true;
        }
        if (listFocused || !pageKeysArmed)
            return false;
        if (key === Qt.Key_Left && hasText && hasOriginal && !isConversation) {
            modeChanged(true);
            return true;
        }
        if (key === Qt.Key_Right && hasText && hasOriginal && !isConversation) {
            modeChanged(false);
            return true;
        }
        if (key === Qt.Key_Up) {
            stepPrevious();
            return true;
        }
        if (key === Qt.Key_Down) {
            stepNext();
            return true;
        }
        return false;
    }

    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() {
            root.syncPageKeys();
            root.keyEpoch += 1;
        }
    }

    Shortcut {
        enabled: root.visible && !sheetMenu.opened && !filterMenuOpen()
        sequences: ["Escape"]
        onActivated: root.handlePageKey(Qt.Key_Escape)
    }
    Shortcut {
        enabled: root.pageKeysArmed && root.hasText && root.hasOriginal && !root.isConversation
        sequences: ["Left"]
        onActivated: root.handlePageKey(Qt.Key_Left)
    }
    Shortcut {
        enabled: root.pageKeysArmed && root.hasText && root.hasOriginal && !root.isConversation
        sequences: ["Right"]
        onActivated: root.handlePageKey(Qt.Key_Right)
    }
    Shortcut {
        enabled: root.pageKeysArmed
        sequences: ["Up"]
        onActivated: root.handlePageKey(Qt.Key_Up)
    }
    Shortcut {
        enabled: root.pageKeysArmed
        sequences: ["Down"]
        onActivated: root.handlePageKey(Qt.Key_Down)
    }

    component RoundButton_: Button {
        implicitWidth: 30
        implicitHeight: 30
        padding: 0
        topInset: 0
        bottomInset: 0
        flat: true
        Material.roundedScale: Material.FullScale
    }

    component Segment: Button {
        id: segment
        property bool current: false
        implicitWidth: 80
        implicitHeight: 28
        padding: 0
        topInset: 0
        bottomInset: 0
        flat: true
        Accessible.checkable: true
        Accessible.checked: current
        contentItem: Label {
            text: segment.text
            color: segment.enabled ? theme.foreground : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: Math.min(8, theme.radius)
            color: segment.current ? (theme.colors.accentWash || theme.colors.surface2 || theme.background) : "transparent"
            border.width: 1
            border.color: theme.colors.hairline || theme.colors.selection
        }
    }

    component Spinner: BusyIndicator {
        implicitWidth: 14
        implicitHeight: 14
        padding: 0
        running: !root.reduceMotion
    }

    ColumnLayout {
        id: content
        x: 20
        y: 20
        width: parent.width - 40
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: 7
                color: theme.colors.surface2 || theme.background
                Label {
                    anchors.centerIn: parent
                    text: root.letterText.length > 0 ? root.letterText : "?"
                    color: root.secondaryColor
                    font.pixelSize: 13
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                spacing: 1
                Label {
                    objectName: "historyDetailAppLabel"
                    Layout.fillWidth: true
                    text: root.appLabel
                    color: theme.foreground
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
                RowLayout {
                    spacing: 6
                    Label {
                        objectName: "historyDetailMetadata"
                        text: root.metadataLine
                        color: root.secondaryColor
                        font.pixelSize: 13
                    }
                    Rectangle {
                        objectName: "historyDetailRetriedPill"
                        visible: root.retried
                        implicitWidth: retriedText.implicitWidth + 12
                        implicitHeight: 18
                        radius: 9
                        color: theme.colors.accentWash || theme.colors.surface2 || theme.background
                        Label {
                            id: retriedText
                            anchors.centerIn: parent
                            text: "Retried"
                            color: theme.colors.accentText || theme.foreground
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }

            RoundButton_ {
                objectName: "historyDetailPrevious"
                enabled: root.hasPrevious
                text: "↑"
                Accessible.name: "Previous"
                onClicked: root.stepPrevious()
            }
            RoundButton_ {
                objectName: "historyDetailNext"
                enabled: root.hasNext
                text: "↓"
                Accessible.name: "Next"
                onClicked: root.stepNext()
            }
            Button {
                objectName: "historyDetailCopy"
                visible: !root.isMuted && !root.isFailed
                implicitHeight: 32
                flat: true
                text: root.justCopied ? "Copied" : "Copy"
                Accessible.name: text
                Material.roundedScale: theme.radius
                onClicked: root.copyRequested(root.showOriginal)
            }
            RoundButton_ {
                id: moreButton
                objectName: "historyDetailMore"
                text: "⋯"
                Accessible.name: "More"
                onClicked: sheetMenu.open()

                Menu {
                    id: sheetMenu
                    objectName: "historyDetailMorePopup"
                    y: moreButton.height
                    x: moreButton.width - width
                    width: 240

                    component SheetAction: MenuItem {
                        property bool offered: true
                        visible: offered
                        height: offered ? implicitHeight : 0
                    }

                    SheetAction {
                        objectName: "historySheetCopyFinal"
                        offered: !root.isMuted && !root.isFailed
                        text: root.isConversation ? "Copy latest reply" : "Copy final"
                        onTriggered: root.copyFinalRequested()
                    }
                    SheetAction {
                        objectName: "historySheetCopyOriginal"
                        offered: !root.isConversation && root.copyOriginalAvailable
                        text: "Copy original"
                        onTriggered: root.copyOriginalRequested()
                    }
                    SheetAction {
                        objectName: "historySheetDownload"
                        offered: !root.isConversation && root.downloadAvailable && root.kind === "dictation"
                        text: root.downloadLabel
                        onTriggered: root.downloadRequested()
                    }
                    SheetAction {
                        objectName: "historySheetReport"
                        offered: root.reportAvailable
                        text: "Report a mistake"
                        onTriggered: root.reportRequested()
                    }
                    MenuSeparator {}
                    SheetAction {
                        objectName: "historySheetDelete"
                        text: "Delete"
                        onTriggered: root.deleteRequested()
                    }
                }
            }
            RoundButton_ {
                objectName: "historyDetailClose"
                text: "×"
                Accessible.name: "Close"
                onClicked: root.closeRequested()
            }
        }

        ColumnLayout {
            objectName: "historyDetailFailurePane"
            visible: root.isFailed
            Layout.fillWidth: true
            spacing: 10

            Label {
                text: "⚠"
                color: root.dangerColor
                font.pixelSize: 19
            }
            Label {
                objectName: "historyDetailFailureTitle"
                Layout.fillWidth: true
                text: root.failureTitle
                color: theme.foreground
                font.pixelSize: 14
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "historyDetailFailureMessage"
                Layout.fillWidth: true
                Layout.maximumWidth: 420
                text: root.failureMessage
                color: root.secondaryColor
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            RowLayout {
                visible: root.retryInFlight
                spacing: 7
                Spinner {}
                Label {
                    objectName: "historyDetailRetryStatus"
                    text: root.retryProgress
                    color: root.secondaryColor
                    font.pixelSize: 13
                }
            }
            RowLayout {
                spacing: 10
                Button {
                    objectName: "historyDetailRetry"
                    visible: root.retryAvailable && !root.retryInFlight
                    implicitHeight: 36
                    highlighted: true
                    text: "Retry"
                    Accessible.name: "Retry"
                    Material.roundedScale: theme.radius
                    onClicked: root.retryRequested()
                }
                Button {
                    objectName: "historyDetailDownload"
                    visible: root.downloadAvailable
                    implicitHeight: 36
                    flat: true
                    text: root.downloadLabel
                    Accessible.name: root.downloadLabel
                    ToolTip.text: root.downloadDescription
                    ToolTip.visible: hovered
                    Material.roundedScale: theme.radius
                    onClicked: root.downloadRequested()
                }
            }
        }

        RowLayout {
            objectName: "historyDetailUnfinished"
            visible: root.isUnfinished
            Layout.fillWidth: true
            spacing: 10
            Label {
                text: "⚠"
                color: root.dangerColor
                font.pixelSize: 16
            }
            Label {
                objectName: "historyDetailUnfinishedTitle"
                Layout.fillWidth: true
                text: root.failureTitle
                color: theme.foreground
                font.pixelSize: 14
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Spinner { visible: root.retryInFlight }
            Label {
                visible: root.retryInFlight
                Layout.maximumWidth: 260
                text: root.retryProgress
                color: root.secondaryColor
                font.pixelSize: 13
                elide: Text.ElideRight
            }
            Button {
                objectName: "historyDetailUnfinishedRetry"
                visible: root.retryAvailable && !root.retryInFlight
                implicitHeight: 32
                flat: true
                text: "Retry"
                Accessible.name: "Retry"
                Material.roundedScale: theme.radius
                onClicked: root.retryRequested()
            }
        }

        Label {
            objectName: "historyDetailInlineNote"
            Layout.fillWidth: true
            visible: root.inlineNote.length > 0
            text: root.inlineNote
            color: root.secondaryColor
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }

        ColumnLayout {
            objectName: "historyDetailConversation"
            visible: root.isConversation
            Layout.fillWidth: true
            spacing: 10
            Label {
                objectName: "historyDetailQuotedAsk"
                Layout.fillWidth: true
                visible: root.quotedAsk.length > 0
                text: root.quotedAsk
                color: root.secondaryColor
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            TextEdit {
                objectName: "historyDetailReply"
                Layout.fillWidth: true
                visible: !root.isMuted
                readOnly: true
                selectByMouse: true
                text: root.replyText
                color: theme.foreground
                selectionColor: theme.accent
                font.pixelSize: 20
                wrapMode: Text.Wrap
                Accessible.name: "Kivi's reply"
            }
            Label {
                objectName: "historyDetailOutcome"
                Layout.fillWidth: true
                visible: root.isMuted
                text: root.outcomeText
                color: root.secondaryColor
                font.pixelSize: 20
                wrapMode: Text.Wrap
            }
        }

        ColumnLayout {
            objectName: "historyDetailTextArea"
            visible: !root.isConversation && root.hasText
            Layout.fillWidth: true
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Segment {
                    objectName: "historyDetailOriginalSegment"
                    text: "Original"
                    enabled: root.hasOriginal
                    current: root.showOriginal && root.hasOriginal
                    onClicked: root.modeChanged(true)
                }
                Segment {
                    objectName: "historyDetailFinalSegment"
                    text: "Final"
                    enabled: root.hasOriginal
                    current: !root.showOriginal || !root.hasOriginal
                    onClicked: root.modeChanged(false)
                }
                Label {
                    objectName: "historyDetailOriginalNote"
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    visible: root.originalNote.length > 0
                    text: root.originalNote
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                }
            }

            Flickable {
                Layout.fillWidth: true
                Layout.preferredHeight: 280
                clip: true
                contentWidth: width
                contentHeight: bodyText.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Text {
                    id: bodyText
                    objectName: "historyDetailText"
                    width: parent.width
                    text: root.displayText
                    textFormat: Text.PlainText
                    color: theme.foreground
                    font.pixelSize: root.textSize
                    lineHeight: root.textLineHeight
                    lineHeightMode: Text.FixedHeight
                    wrapMode: Text.Wrap
                    Accessible.name: "Take text"
                    Accessible.role: Accessible.StaticText
                    onTextChanged: {
                        if (root.reduceMotion)
                            opacity = 1.0;
                        else
                            morphAnim.restart();
                    }
                    NumberAnimation {
                        id: morphAnim
                        target: bodyText
                        property: "opacity"
                        from: 0.35
                        to: 1.0
                        duration: 140
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
    }
}
