import QtQuick
import QtQuick.Layouts

// Takes that did not come through, with the ways to try them again.
Rectangle {
    id: panel

    property string title: ""
    property var rows: []
    property var acks: ({})
    property bool busy: false
    property bool retryAllVisible: false
    property string retryAllTooltip: ""
    property string retryAllName: ""
    property string status: ""
    property bool done: false
    property bool showMoreVisible: false

    signal rowClicked(string key)
    signal retryClicked(string key)
    signal retryAllClicked()
    signal dismissClicked(string key)
    signal showMoreClicked()
    signal controlFocused(Item control, bool focused)

    implicitHeight: content.implicitHeight + 18
    radius: 8
    color: theme.colors.surface1
    border.width: 1
    border.color: theme.colors.hairline

    ColumnLayout {
        id: content
        x: 11
        y: 9
        width: panel.width - 22
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 0

            Rectangle {
                Layout.preferredWidth: 4
                Layout.preferredHeight: 4
                Layout.rightMargin: 6
                radius: 1
                color: theme.colors.stateError
            }
            Text {
                Layout.rightMargin: 12
                text: panel.title
                font.family: theme.readingFont
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.letterSpacing: 0.4
                color: theme.colors.inkSecondary
            }
            Text {
                id: recovery
                objectName: "TrayLedgerView.RecoveryStatus"
                Layout.fillWidth: true
                Layout.rightMargin: panel.retryAllVisible ? 10 : 0
                text: panel.status
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignRight
                font.family: theme.displayFont
                font.pixelSize: 11
                color: panel.done ? theme.accent : theme.colors.inkTertiary
                onTextChanged: if (recovery.text.length > 0) recovery.Accessible.announce(recovery.text, Accessible.Polite)
            }
            TrayButton {
                objectName: "TrayLedgerView.RetryAll"
                visible: panel.retryAllVisible
                plain: true
                text: "retry all"
                ink: theme.accent
                font.pixelSize: 11
                tip: panel.retryAllTooltip
                Accessible.name: panel.retryAllName
                onClicked: panel.retryAllClicked()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 0

            Repeater {
                model: panel.rows

                RowLayout {
                    id: failedRow

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 0

                    TrayTakeRow {
                        objectName: "TrayLedgerView.FailedTakeRow"
                        Layout.fillWidth: true
                        row: failedRow.modelData
                        ack: panel.acks[failedRow.modelData.key]
                        topRule: failedRow.index > 0
                        onClicked: panel.rowClicked(failedRow.modelData.key)
                        onActiveFocusChanged: panel.controlFocused(this, activeFocus)
                    }
                    TrayButton {
                        property string focusKey: failedRow.modelData.key + ":retry"

                        objectName: "TrayLedgerView.RetryFailedTake"
                        Layout.leftMargin: 8
                        visible: failedRow.modelData.canRetry
                        enabled: !panel.busy
                        plain: true
                        leftPadding: 6
                        rightPadding: 6
                        topPadding: 3
                        bottomPadding: 3
                        text: failedRow.modelData.retrying ? "retrying…" : "retry"
                        ink: failedRow.modelData.retrying ? theme.colors.inkTertiary : theme.accent
                        font.family: theme.displayFont
                        font.pixelSize: 11
                        tip: "retry — reformat the saved text, or replay the retained audio"
                        Accessible.name: "retry this take"
                        onClicked: panel.retryClicked(failedRow.modelData.key)
                        onActiveFocusChanged: panel.controlFocused(this, activeFocus)
                    }
                    TrayButton {
                        id: dismiss

                        property string focusKey: failedRow.modelData.key + ":dismiss"

                        objectName: "TrayLedgerView.DismissFailedTake"
                        Layout.leftMargin: 8
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        enabled: !panel.busy
                        plain: true
                        tip: "dismiss — clears this failed take from the list"
                        Accessible.name: "dismiss failed take"
                        onClicked: panel.dismissClicked(failedRow.modelData.key)
                        onActiveFocusChanged: panel.controlFocused(this, activeFocus)

                        contentItem: Item {
                            TrayGlyph {
                                anchors.centerIn: parent
                                width: 10
                                height: 10
                                kind: "cross"
                                ink: dismiss.hovered ? theme.foreground : theme.colors.inkTertiary
                            }
                        }
                    }
                }
            }
        }

        TrayButton {
            property string focusKey: "failed:more"

            objectName: "TrayLedgerView.ShowMoreFailedTakes"
            Layout.topMargin: 8
            visible: panel.showMoreVisible
            text: "show more failed takes"
            onClicked: panel.showMoreClicked()
            onActiveFocusChanged: panel.controlFocused(this, activeFocus)
        }
    }
}
