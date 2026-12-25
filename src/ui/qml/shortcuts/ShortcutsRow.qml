import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "shortcutsRow"
    implicitHeight: contentRow.implicitHeight + 24
    implicitWidth: 720
    radius: Math.min(10, Math.max(0, theme.radius))
    color: selected ? (theme.colors.accentWash || theme.colors.surface2 || theme.colors.surface1 || theme.background)
                    : (hover.hovered ? (theme.colors.surface1 || theme.background) : "transparent")
    border.width: 0

    property string shortcutId: ""
    property int index: 0
    property string trigger: ""
    property string preview: ""
    property string spokenPreview: ""
    property bool activeShortcut: true
    property bool selected: false
    property string query: ""
    property var triggerSegments: []
    property var previewSegments: []
    property bool imported: false
    property bool stacked: width < 760
    property int phraseWidth: 220
    readonly property string namePreview: spokenPreview.length > 0 ? spokenPreview : preview
    readonly property string inactiveTooltip: activeShortcut ? "" : "Not in use"

    signal clicked(string id)
    signal editRequested(string id)
    signal deleteRequested(string id)
    signal menuRequested(string id)

    function escapeHtml(value) {
        return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    function richPiece(value) {
        return escapeHtml(value).replace(/\r\n|[\n\r\v\f\u0085\u2028\u2029]/g, "<br>");
    }

    function segmentMarked(segment) {
        if (!segment || !segment.match)
            return false;
        const needle = String(root.query || "").trim().toLowerCase();
        if (needle.length === 0)
            return true;
        return String(segment.text || "").toLowerCase().indexOf(needle) >= 0;
    }

    function segmentsHtml(text, segments) {
        if (!segments || segments.length === 0)
            return richPiece(text);
        let html = "";
        for (let i = 0; i < segments.length; ++i) {
            const piece = richPiece(segments[i].text || "");
            html += segmentMarked(segments[i])
                    ? ("<span style=\"background-color: rgba(252,252,98,0.55)\">" + piece + "</span>")
                    : piece;
        }
        return html;
    }

    Accessible.role: Accessible.Button
    Accessible.name: trigger + (namePreview.length > 0 ? ". " + namePreview : "")
    Accessible.description: "Opens the shortcut to edit"
    opacity: activeShortcut ? 1.0 : 0.58

    HoverHandler { id: hover }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked(root.shortcutId)
    }

    RowLayout {
        id: contentRow
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        anchors.topMargin: 12
        spacing: 10

        Label {
            objectName: "shortcutsRowNumber"
            Layout.preferredWidth: 30
            text: (root.index + 1) + "."
            color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            horizontalAlignment: Text.AlignRight
        }

        ColumnLayout {
            visible: root.stacked
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 2

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    objectName: root.stacked ? "shortcutsRowTrigger" : ""
                    Layout.fillWidth: true
                    textFormat: Text.RichText
                    text: root.segmentsHtml(root.trigger, root.triggerSegments)
                    color: theme.foreground
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    Accessible.ignored: true
                    HoverHandler { id: stackedTriggerHover }
                    ToolTip.text: root.inactiveTooltip
                    ToolTip.visible: root.inactiveTooltip.length > 0 && stackedTriggerHover.hovered
                }
                Label {
                    objectName: root.stacked && root.imported ? "shortcutsRowImportedMark" : ""
                    visible: root.imported
                    text: "⇩"
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 13
                    Accessible.name: "Imported"
                    ToolTip.text: "Imported from Wispr Flow"
                }
            }

            Text {
                objectName: root.stacked ? "shortcutsRowPreview" : ""
                Layout.fillWidth: true
                textFormat: Text.RichText
                text: root.segmentsHtml(root.preview, root.previewSegments)
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                Accessible.ignored: true
            }
        }

        Text {
            visible: !root.stacked
            objectName: root.stacked ? "" : "shortcutsRowTrigger"
            Layout.preferredWidth: root.phraseWidth
            Layout.maximumWidth: root.phraseWidth
            textFormat: Text.RichText
            text: root.segmentsHtml(root.trigger, root.triggerSegments)
            color: theme.foreground
            font.pixelSize: 15
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            maximumLineCount: 2
            Accessible.ignored: true
            HoverHandler { id: wideTriggerHover }
            ToolTip.text: root.inactiveTooltip
            ToolTip.visible: root.inactiveTooltip.length > 0 && wideTriggerHover.hovered
        }

        Text {
            visible: !root.stacked
            objectName: root.stacked ? "" : "shortcutsRowPreview"
            Layout.fillWidth: true
            textFormat: Text.RichText
            text: root.segmentsHtml(root.preview, root.previewSegments)
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            elide: Text.ElideRight
            maximumLineCount: 2
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }

        Label {
            visible: !root.stacked && root.imported
            objectName: !root.stacked && root.imported ? "shortcutsRowImportedMark" : ""
            text: "⇩"
            color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            Accessible.name: "Imported"
            ToolTip.text: "Imported from Wispr Flow"
        }

        Button {
            id: menuButton
            objectName: "shortcutsRowMenu"
            implicitWidth: 32
            implicitHeight: 32
            flat: true
            text: "⋯"
            Accessible.name: "Shortcut actions"
            onClicked: {
                if (rowMenu.opened)
                    rowMenu.close();
                else
                    rowMenu.open();
            }
            Popup {
                id: rowMenu
                objectName: "shortcutsRowMenuPopup"
                y: menuButton.height
                x: menuButton.width - width
                width: 140
                padding: 4
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle {
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(10, Math.max(0, theme.radius))
                }
                contentItem: ColumnLayout {
                    spacing: 2
                    Button {
                        objectName: "shortcutsMenuEdit"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        flat: true
                        text: "Edit"
                        Accessible.name: "Edit"
                        onClicked: {
                            rowMenu.close();
                            root.editRequested(root.shortcutId);
                        }
                    }
                    Button {
                        objectName: "shortcutsMenuDelete"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        flat: true
                        text: "Delete"
                        Accessible.name: "Delete"
                        onClicked: {
                            rowMenu.close();
                            root.deleteRequested(root.shortcutId);
                        }
                    }
                }
            }
        }
    }
}
