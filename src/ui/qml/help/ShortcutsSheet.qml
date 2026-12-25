import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "ShortcutCatalog.js" as ShortcutCatalog
import ".."

Popup {
    id: root

    property var dictateKeycaps: []
    property var heyKiviKeycaps: []
    property bool holdable: true
    property bool escCancels: false
    property var pasteLastKeycaps: []
    property int sidebarSectionCount: 0
    property var capabilities: ({})

    readonly property real columnGap: 28
    readonly property real groupGap: 18
    readonly property real rowMinHeight: 34
    readonly property var columns: ShortcutCatalog.groups({
        dictate: dictateKeycaps,
        holdable: holdable,
        heyKivi: heyKiviKeycaps,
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
        root.closeRequested();
    }

    onOpened: contentRoot.forceActiveFocus()

    objectName: "shortcutsSheet"
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnPressOutside
    background: Item {}
    anchors.centerIn: Overlay.overlay

    contentItem: Item {
        id: contentRoot

        implicitWidth: chrome.implicitWidth
        implicitHeight: chrome.implicitHeight
        focus: true

        Keys.onPressed: function(event) {
            if (event.modifiers !== Qt.NoModifier)
                return;
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                root.requestClose();
                event.accepted = true;
            }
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
                            model: root.columns

                            delegate: ColumnLayout {
                                id: columnItem
                                required property var modelData
                                readonly property var columnGroups: modelData
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: root.groupGap

                                Repeater {
                                    model: columnItem.columnGroups

                                    delegate: ColumnLayout {
                                        id: groupItem
                                        required property var modelData
                                        readonly property var group: modelData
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
                                            model: groupItem.group.rows

                                            delegate: Item {
                                                id: rowItem
                                                required property var modelData
                                                required property int index
                                                readonly property var row: modelData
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
                                                            model: rowItem.row.keys

                                                            delegate: Keycap {
                                                                required property var modelData
                                                                label: modelData
                                                            }
                                                        }
                                                    }
                                                }

                                                Rectangle {
                                                    anchors.bottom: parent.bottom
                                                    width: parent.width
                                                    height: 1
                                                    visible: rowItem.index < groupItem.group.rows.length - 1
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
