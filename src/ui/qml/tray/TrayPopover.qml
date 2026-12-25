import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// The tray popover. It shows what its properties say and reports what was
// asked for; BoundTrayPopover.qml connects it to the view model.
Rectangle {
    id: root

    property bool signedIn: false
    property string talkKey: ""
    property string narrationText: ""
    property string narrationTone: ""
    property string clipboardLabel: "system clipboard off"
    property string clipboardTooltip: ""
    property string searchQuery: ""
    property bool searching: false
    property string emptyText: ""
    property bool refreshFailed: false
    property var recentRows: []
    property bool failedVisible: false
    property string failedTitle: ""
    property var failedRows: []
    property bool retryBusy: false
    property bool retryAllVisible: false
    property string retryAllTooltip: ""
    property string retryAllName: ""
    property string recoveryStatus: ""
    property bool recoveryDone: false
    property bool showMoreVisible: false
    property var copyAcks: ({})
    // The window lowers this on a screen too short for the full height.
    property int availableHeight: 640

    signal openClicked()
    signal historyClicked()
    signal settingsClicked()
    signal quitClicked()
    signal dismissClicked()
    signal clipboardToggleClicked()
    signal searchEdited(string query)
    signal refreshClicked()
    signal rowClicked(string key)
    signal retryClicked(string key)
    signal retryAllClicked()
    signal dismissFailedClicked(string key)
    signal showMoreClicked()
    // The key of the row control with focus, or "" for none.
    signal rowFocusChanged(string key)

    // The popover was just shown.
    function opened() {
        body.contentY = 0
        root.forceActiveFocus()
    }

    // Focus the row control with this key, or the search box.
    function focusRow(key) {
        const control = key === "search" ? null : findControl(rows, key)
        if (control)
            control.forceActiveFocus(Qt.TabFocusReason)
        else
            search.forceActiveFocus(Qt.TabFocusReason)
    }

    function findControl(item, key) {
        if (item.focusKey === key && item.enabled && item.visible)
            return item
        for (let i = 0; i < item.children.length; ++i) {
            const found = findControl(item.children[i], key)
            if (found)
                return found
        }
        return null
    }

    function reveal(control) {
        const top = control.mapToItem(rows, 0, 0).y
        if (top < body.contentY)
            body.contentY = top
        else if (top + control.height > body.contentY + body.height)
            body.contentY = top + control.height - body.height
    }

    function controlFocused(control, focused) {
        rowFocusChanged(focused ? control.focusKey : "")
        // The layout may not have placed a freshly built row yet.
        if (focused)
            Qt.callLater(() => { if (control && control.activeFocus) reveal(control) })
    }

    onSearchQueryChanged: if (search.text !== searchQuery) search.text = searchQuery

    width: 320
    height: implicitHeight
    implicitWidth: 320
    implicitHeight: header.height + body.height + footer.height + 24
    radius: 12
    color: theme.background
    border.width: 1
    border.color: theme.colors.hairline
    focus: true

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape)
            root.dismissClicked()
        else if (event.key === Qt.Key_Q && event.modifiers === Qt.ControlModifier)
            root.quitClicked()
        else if (event.key === Qt.Key_Comma && event.modifiers === Qt.ControlModifier)
            root.settingsClicked()
        else
            return
        event.accepted = true
    }

    ColumnLayout {
        id: header
        x: 12
        y: 12
        width: root.width - 24
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 16

            TrayButton {
                objectName: "TrayLedgerView.Open_Click"
                plain: true
                Layout.preferredHeight: 28
                Accessible.name: "open kivi"
                onClicked: root.openClicked()

                contentItem: Item {
                    implicitWidth: 27
                    Image {
                        anchors.centerIn: parent
                        width: 25
                        height: 13
                        sourceSize: Qt.size(100, 52)
                        source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg"
                                            : "qrc:/brand/kivi-wordmark-dark.svg"
                    }
                }
            }
            Item { Layout.fillWidth: true }
            TrayButton {
                objectName: "TrayLedgerView.Open_Click.2"
                plain: true
                Layout.preferredHeight: 28
                text: "open kivi"
                ink: theme.accent
                onClicked: root.openClicked()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            Layout.bottomMargin: 16
            radius: 8
            color: theme.colors.surface1
            border.width: 1
            border.color: theme.colors.hairline

            Row {
                anchors.centerIn: parent
                spacing: 4
                visible: root.narrationText.length === 0

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "press"
                    font.family: theme.readingFont
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: theme.colors.inkTertiary
                }
                Keycap {
                    objectName: "TrayLedgerView.HintKeycap"
                    anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: 20
                    label: root.talkKey
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "anywhere to talk"
                    font.family: theme.readingFont
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: theme.colors.inkTertiary
                }
            }
            Text {
                id: hint
                objectName: "TrayLedgerView.Hint"
                anchors.fill: parent
                anchors.margins: 8
                visible: root.narrationText.length > 0
                text: root.narrationText
                textFormat: Text.PlainText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.family: theme.readingFont
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: root.narrationTone === "warn" ? theme.colors.stateError
                       : root.narrationTone === "listen" ? theme.colors.stateListening
                       : root.narrationTone === "dim" ? theme.colors.inkTertiary
                       : theme.colors.inkSecondary
                onTextChanged: if (hint.text.length > 0) hint.Accessible.announce(hint.text, Accessible.Polite)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.bottomMargin: 16
            color: theme.colors.hairline
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 8

            Text {
                Layout.fillWidth: true
                text: "recent takes"
                font.family: theme.displayFont
                font.pixelSize: 11
                font.letterSpacing: 0.88
                color: theme.colors.inkTertiary
            }
            TrayButton {
                objectName: "TrayLedgerView.ClipboardToggle"
                plain: true
                enabled: root.signedIn
                text: root.clipboardLabel
                font.family: theme.displayFont
                font.pixelSize: 10
                tip: root.clipboardTooltip
                onClicked: root.clipboardToggleClicked()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 29
            Layout.bottomMargin: 8
            radius: 8
            color: theme.colors.surface1
            border.width: 1
            border.color: search.activeFocus ? theme.accent : theme.colors.hairline

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6

                TrayGlyph { kind: "search" }
                TextInput {
                    id: search
                    objectName: "TrayLedgerView.Search"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    activeFocusOnTab: true
                    selectByMouse: true
                    maximumLength: 512
                    verticalAlignment: TextInput.AlignVCenter
                    font.family: theme.readingFont
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: theme.foreground
                    selectionColor: theme.accent
                    selectedTextColor: theme.accentForeground
                    Accessible.role: Accessible.EditableText
                    Accessible.name: "search history"
                    onTextEdited: root.searchEdited(text)

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: search.text.length === 0
                        text: "search history"
                        font: search.font
                        color: theme.colors.inkTertiary
                    }
                }
                TrayButton {
                    objectName: "TrayLedgerView.ClearSearch"
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    plain: true
                    visible: search.text.length > 0
                    Accessible.name: "clear search"
                    onClicked: {
                        search.clear()
                        root.searchEdited("")
                        search.forceActiveFocus()
                    }

                    contentItem: Item {
                        TrayGlyph {
                            anchors.centerIn: parent
                            width: 11
                            height: 11
                            kind: "clear"
                        }
                    }
                }
            }
        }
    }

    Flickable {
        id: body
        objectName: "TrayLedgerView.RowsScroll"
        x: 12
        anchors.top: header.bottom
        width: root.width - 24
        height: Math.max(0, Math.min(rows.implicitHeight, root.searching ? 320 : 340,
                                     root.availableHeight - header.height - footer.height - 24))
        contentWidth: width
        contentHeight: rows.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar { policy: body.contentHeight > body.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }

        ColumnLayout {
            id: rows
            width: body.width
            spacing: 0

            TrayButton {
                objectName: "TrayLedgerView.SignIn"
                visible: !root.signedIn
                text: "sign in to see your takes →"
                font.family: theme.displayFont
                font.pixelSize: 11
                onClicked: root.openClicked()
            }
            Text {
                objectName: "TrayLedgerView.Empty"
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.bottomMargin: 8
                visible: root.emptyText.length > 0
                text: root.emptyText
                wrapMode: Text.Wrap
                font.family: theme.readingFont
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: theme.colors.inkTertiary
            }
            TrayButton {
                objectName: "TrayLedgerView.RefreshError"
                visible: root.refreshFailed
                text: "try again"
                onClicked: root.refreshClicked()
            }
            Repeater {
                model: root.recentRows

                TrayTakeRow {
                    required property var modelData
                    required property int index

                    objectName: "TrayLedgerView.RecentTakeRow"
                    Layout.fillWidth: true
                    row: modelData
                    ack: root.copyAcks[modelData.key]
                    topRule: index > 0
                    onClicked: root.rowClicked(modelData.key)
                    onActiveFocusChanged: root.controlFocused(this, activeFocus)
                }
            }
            TrayFailedPanel {
                objectName: "TrayLedgerView.FailedPanel"
                Layout.fillWidth: true
                Layout.topMargin: 12
                visible: root.failedVisible
                title: root.failedTitle
                rows: root.failedRows
                acks: root.copyAcks
                busy: root.retryBusy
                retryAllVisible: root.retryAllVisible
                retryAllTooltip: root.retryAllTooltip
                retryAllName: root.retryAllName
                status: root.recoveryStatus
                done: root.recoveryDone
                showMoreVisible: root.showMoreVisible
                onRowClicked: key => root.rowClicked(key)
                onRetryClicked: key => root.retryClicked(key)
                onRetryAllClicked: root.retryAllClicked()
                onDismissClicked: key => root.dismissFailedClicked(key)
                onShowMoreClicked: root.showMoreClicked()
                onControlFocused: (control, focused) => root.controlFocused(control, focused)
            }
        }
    }

    ColumnLayout {
        id: footer
        x: 12
        anchors.top: body.bottom
        width: root.width - 24
        spacing: 0

        TrayButton {
            objectName: "TrayLedgerView.History_Click"
            Layout.topMargin: 10
            Layout.bottomMargin: 16
            framed: true
            text: "all takes →"
            onClicked: root.historyClicked()
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.bottomMargin: 16
            color: theme.colors.hairline
        }
        RowLayout {
            Layout.fillWidth: true

            TrayButton {
                id: settings
                objectName: "TrayLedgerView.Settings_Click"
                text: "settings"
                tip: "settings (Ctrl+,)"
                onClicked: root.settingsClicked()

                contentItem: Row {
                    spacing: 6
                    TrayGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "gear"
                        ink: theme.foreground
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: settings.text
                        font: settings.font
                        color: settings.ink
                    }
                }
            }
            Item { Layout.fillWidth: true }
            TrayButton {
                objectName: "TrayLedgerView.Quit_Click"
                text: "quit kivi"
                ink: theme.colors.stateError
                tip: "quit kivi (Ctrl+Q)"
                onClicked: root.quitClicked()
            }
        }
    }
}
