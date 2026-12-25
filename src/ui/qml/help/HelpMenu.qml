import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "HelpState.js" as HelpState

// Anchored Help popup: problem blocks first, then the menu rows.
Popup {
    id: root

    property bool microphoneOff: false
    property bool offline: false
    property bool retainsFailedAudio: true
    property string issuesUrl: "https://github.com/prathamdby/kivi-linux-desktop/issues"
    property int highlightIndex: -1

    readonly property var problems: HelpState.problems(microphoneOff, offline)
    readonly property int rowCount: 4

    signal howToRequested()
    signal shortcutsRequested()
    signal reportProblemRequested(string url)
    signal settingsRequested()
    signal fixRequested(string kind)
    signal closeRequested()

    function moveHighlight(down) {
        highlightIndex = HelpState.nextHighlight(highlightIndex, down, rowCount)
    }

    function activateHighlight() {
        if (highlightIndex >= 0 && highlightIndex < rowCount)
            activateRow(highlightIndex)
    }

    function activateRow(index) {
        if (!root.opened)
            return;
        root.close();
        if (index === 0)
            root.howToRequested();
        else if (index === 1)
            root.shortcutsRequested();
        else if (index === 2)
            root.reportProblemRequested(root.issuesUrl);
        else if (index === 3)
            root.settingsRequested();
    }

    function fixProblem(kind) {
        if (!root.opened)
            return;
        root.close();
        root.fixRequested(kind);
    }

    function requestClose() {
        if (root.opened)
            root.close();
    }

    function toggle() {
        if (root.opened)
            root.requestClose();
        else
            root.open();
    }

    objectName: "helpMenu"
    width: 272
    height: contentItem ? contentItem.implicitHeight : 0
    padding: 0
    modal: true
    dim: false
    focus: true
    closePolicy: Popup.CloseOnPressOutside
    background: Item {}

    onOpened: {
        highlightIndex = -1;
        content.forceActiveFocus();
    }
    onClosed: {
        highlightIndex = -1;
        root.closeRequested();
    }

    contentItem: Item {
        id: content

        implicitWidth: 272
        implicitHeight: card.height + 12
        focus: true

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                root.requestClose();
                event.accepted = true;
            } else if (event.key === Qt.Key_Up) {
                root.moveHighlight(false);
                event.accepted = true;
            } else if (event.key === Qt.Key_Down) {
                root.moveHighlight(true);
                event.accepted = true;
            } else if (event.key === Qt.Key_Tab) {
                root.moveHighlight((event.modifiers & Qt.ShiftModifier) === 0);
                event.accepted = true;
            } else if (event.key === Qt.Key_Backtab) {
                root.moveHighlight(false);
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                root.activateHighlight();
                event.accepted = true;
            } else if ((event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) !== 0) {
                root.close();
            }
        }

        Rectangle {
            id: card
            objectName: "kshell.help"
            x: 6
            y: 6
            width: 260
            height: contentColumn.implicitHeight + 12
            radius: Math.min(14, theme.radius)
            color: theme.colors.surface1 || theme.background
            border.width: 1
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

            Accessible.role: Accessible.PopupMenu
            Accessible.name: "Help"

            ColumnLayout {
                id: contentColumn
                x: 0
                y: 6
                width: 260
                spacing: 0

                Item {
                    visible: root.problems.length > 0
                    Layout.fillWidth: true
                    implicitHeight: visible ? problemColumn.implicitHeight + 8 : 0

                    ColumnLayout {
                        id: problemColumn
                        x: 4
                        y: 4
                        width: parent.width - 8
                        spacing: 4

                        Repeater {
                            model: root.problems

                            delegate: HelpProblemBlock {
                                required property var modelData
                                kind: modelData
                                problemTitle: HelpState.title(modelData)
                                problemLine: HelpState.line(modelData, root.retainsFailedAudio)
                                onFixRequested: function(kind) { root.fixProblem(kind) }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: root.problems.length > 0
                    objectName: "HelpMenu.SeparatorProblems"
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.topMargin: 6
                    Layout.bottomMargin: 6
                    Layout.preferredHeight: 1
                    color: theme.colors.hairline || theme.colors.border1
                }

                HelpMenuRow {
                    rowId: "HelpMenu.HowTo"
                    title: "How to use Kivi"
                    glyph: "spark"
                    highlighted: root.highlightIndex === 0
                    onActivated: root.activateRow(0)
                }

                HelpMenuRow {
                    rowId: "HelpMenu.Shortcuts"
                    title: "Keyboard shortcuts"
                    hint: "Ctrl+/"
                    glyph: "keys"
                    highlighted: root.highlightIndex === 1
                    onActivated: root.activateRow(1)
                }

                Rectangle {
                    objectName: "HelpMenu.SeparatorReport"
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.topMargin: 6
                    Layout.bottomMargin: 6
                    Layout.preferredHeight: 1
                    color: theme.colors.hairline || theme.colors.border1
                }

                HelpMenuRow {
                    rowId: "HelpMenu.Report"
                    title: "Report a problem"
                    glyph: "warn"
                    highlighted: root.highlightIndex === 2
                    onActivated: root.activateRow(2)
                }

                Rectangle {
                    objectName: "HelpMenu.SeparatorSettings"
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.topMargin: 6
                    Layout.bottomMargin: 6
                    Layout.preferredHeight: 1
                    color: theme.colors.hairline || theme.colors.border1
                }

                HelpMenuRow {
                    rowId: "HelpMenu.Settings"
                    title: "Settings"
                    hint: "Ctrl+,"
                    glyph: "settings"
                    highlighted: root.highlightIndex === 3
                    onActivated: root.activateRow(3)
                }
            }
        }
    }
}
