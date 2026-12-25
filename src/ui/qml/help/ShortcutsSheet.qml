import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "ShortcutCatalog.js" as ShortcutCatalog
import "../welcome/Chords.mjs" as Chords
import ".."

Popup {
    id: root

    property string desktop: ""
    property var dictateKeycaps
    property var heyKiviKeycaps
    property bool holdable: true
    property bool escCancels: false
    property var pasteLastKeycaps: []
    property int sidebarSectionCount: 0
    property var capabilities: ({})

    readonly property real columnGap: 28
    readonly property real groupGap: 18
    readonly property real rowMinHeight: 34
    readonly property var columns: ShortcutCatalog.groups({
        dictate: (dictateKeycaps === undefined || dictateKeycaps === null)
                 ? Chords.keys(Chords.defaultTalk(desktop)) : dictateKeycaps,
        holdable: holdable,
        heyKivi: (heyKiviKeycaps === undefined || heyKiviKeycaps === null)
                 ? Chords.keys(Chords.defaultHeyKivi(desktop)) : heyKiviKeycaps,
        escCancels: escCancels,
        pasteLast: pasteLastKeycaps,
        sidebarSectionCount: sidebarSectionCount
    }, capabilities)
    readonly property real maxBodyHeight: Math.max(140, (Overlay.overlay ? Overlay.overlay.height : 720) - 190)

    signal closeRequested()

    function requestClose() {
        if (!root.opened)
            return;
        root.close();
    }

    onOpened: contentRoot.forceActiveFocus()
    onClosed: root.closeRequested()

    objectName: "shortcutsSheet"
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    enter: null
    exit: null
    background: Item {}
    anchors.centerIn: Overlay.overlay

    contentItem: Item {
        id: contentRoot

        implicitWidth: chrome.implicitWidth
        implicitHeight: chrome.implicitHeight
        focus: true

        Keys.onEscapePressed: function(event) {
            root.requestClose();
            event.accepted = true;
        }

        HelpDialogChrome {
            id: chrome
            title: "Keyboard shortcuts"
            subtitle: "Change the talking keys in Settings"
            dialogId: "KeyboardShortcuts"
            cardWidth: 640
            onCloseRequested: root.requestClose()

            Item {
                Layout.fillWidth: true
                implicitHeight: Math.min(columnsRow.implicitHeight, root.maxBodyHeight)

                Flickable {
                    id: flick
                    anchors.fill: parent
                    contentWidth: width
                    contentHeight: columnsRow.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    interactive: contentHeight > height
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    RowLayout {
                        id: columnsRow
                        width: flick.width
                        spacing: root.columnGap

                        Repeater {
                            model: root.columns.length

                            delegate: ColumnLayout {
                                id: columnItem
                                required property int index
                                readonly property var columnGroups: root.columns[index]
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: root.groupGap

                                Repeater {
                                    model: columnItem.columnGroups.length

                                    delegate: ColumnLayout {
                                        id: groupItem
                                        required property int index
                                        readonly property var group: columnItem.columnGroups[index]
                                        readonly property var rows: group && group.rows ? group.rows : []
                                        readonly property int rowCount: rows.length
                                        objectName: "ShortcutGroup." + group.id
                                        Layout.fillWidth: true
                                        spacing: 0

                                        Label {
                                            Layout.fillWidth: true
                                            Layout.bottomMargin: 4
                                            text: groupItem.group.title
                                            color: theme.colors.inkSecondary || theme.colors.muted
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            wrapMode: Text.Wrap
                                            Accessible.role: Accessible.Heading
                                            Accessible.name: groupItem.group.title
                                        }

                                        Repeater {
                                            model: groupItem.rowCount

                                            delegate: Item {
                                                id: rowItem
                                                required property int index
                                                readonly property var row: groupItem.rows[index]
                                                readonly property var keyList: row && row.keys ? row.keys : []
                                                readonly property int keyCount: keyList.length
                                                readonly property string spokenName: ShortcutCatalog.spokenName(row)

                                                objectName: "ShortcutRow." + row.id
                                                Layout.fillWidth: true
                                                implicitHeight: Math.max(root.rowMinHeight, rowLayout.implicitHeight + 12)
                                                Accessible.role: Accessible.StaticText
                                                Accessible.name: spokenName

                                                RowLayout {
                                                    id: rowLayout
                                                    x: 0
                                                    y: 6
                                                    width: parent.width
                                                    spacing: 28

                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        Layout.alignment: Qt.AlignVCenter
                                                        spacing: 2

                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: rowItem.row.title
                                                            color: theme.foreground
                                                            font.pixelSize: 14
                                                            wrapMode: Text.Wrap
                                                        }

                                                        Label {
                                                            Layout.fillWidth: true
                                                            visible: rowItem.row.note !== null && rowItem.row.note !== ""
                                                            text: rowItem.row.note !== null ? rowItem.row.note : ""
                                                            color: theme.colors.inkTertiary || theme.colors.inkSecondary || theme.colors.muted
                                                            font.pixelSize: 12
                                                            wrapMode: Text.Wrap
                                                        }
                                                    }

                                                    Row {
                                                        Layout.alignment: Qt.AlignVCenter
                                                        spacing: 3

                                                        Repeater {
                                                            model: rowItem.keyCount

                                                            delegate: Keycap {
                                                                required property int index
                                                                label: rowItem.keyList[index]
                                                            }
                                                        }
                                                    }
                                                }

                                                Rectangle {
                                                    anchors.bottom: parent.bottom
                                                    width: parent.width
                                                    height: 1
                                                    visible: rowItem.index < groupItem.rowCount - 1
                                                    color: theme.colors.hairline || theme.colors.border1
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
