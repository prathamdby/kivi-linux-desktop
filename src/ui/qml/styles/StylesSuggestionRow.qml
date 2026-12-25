import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "stylesSuggestionRow-" + suggestionId
    implicitWidth: 320
    implicitHeight: card.implicitHeight + 2
    radius: Math.min(12, Math.max(0, theme.radius))
    color: hover.hovered && enabled ? (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                                    : (theme.colors.surface1 || theme.background)
    border.width: 1
    border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
    opacity: enabled ? 1 : 0.6

    property string suggestionId: ""
    property string name: ""
    property string shortName: ""
    property string ruleText: ""
    property string before: ""
    property string after: ""
    property var beforeChanged: []
    property var afterChanged: []
    property bool busy: false

    readonly property string title: shortName.length > 0 ? shortName : name
    readonly property string accessibleName: before.length > 0
            ? "Add suggested custom rule: " + name + ". For example, " + before + " becomes " + after
            : "Add suggested custom rule: " + name

    signal accepted()

    HoverHandler { id: hover }

    function escapeHtml(value) {
        return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    function markedHtml(source, fragments, lit) {
        const text = String(source || "")
        const pieces = []
        for (let i = 0; i < fragments.length; ++i) {
            const fragment = String(fragments[i] || "")
            if (fragment.length === 0)
                continue
            const at = text.indexOf(fragment)
            if (at >= 0)
                pieces.push({ start: at, length: fragment.length })
        }
        pieces.sort(function(a, b) { return a.start - b.start })
        let html = ""
        let cursor = 0
        const wash = theme.colors.accentWash || theme.colors.accent
        for (let i = 0; i < pieces.length; ++i) {
            const piece = pieces[i]
            if (piece.start < cursor)
                continue
            if (piece.start > cursor)
                html += escapeHtml(text.slice(cursor, piece.start)).replace(/\n/g, "<br/>")
            const chunk = escapeHtml(text.slice(piece.start, piece.start + piece.length)).replace(/\n/g, "<br/>")
            html += lit
                    ? "<span style=\"background-color: " + wash + ";\">" + chunk + "</span>"
                    : "<u>" + chunk + "</u>"
            cursor = piece.start + piece.length
        }
        if (cursor < text.length)
            html += escapeHtml(text.slice(cursor)).replace(/\n/g, "<br/>")
        return html
    }

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled && !root.busy
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.accepted()
    }

    ColumnLayout {
        id: card
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                objectName: "stylesSuggestionName"
                Layout.fillWidth: true
                text: root.title
                color: theme.foreground
                font.pixelSize: 15
                font.weight: Font.DemiBold
                font.family: theme.displayFont
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                Accessible.ignored: true
            }
            Rectangle {
                implicitWidth: 24
                implicitHeight: 24
                radius: 12
                color: theme.accent
                BusyIndicator {
                    visible: root.busy
                    running: root.busy
                    anchors.centerIn: parent
                    width: 12
                    height: 12
                }
                Label {
                    visible: !root.busy
                    anchors.centerIn: parent
                    text: "+"
                    color: theme.accentForeground
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    Accessible.ignored: true
                }
            }
        }

        Text {
            objectName: "stylesSuggestionBefore"
            visible: root.before.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 12
            textFormat: Text.RichText
            text: root.markedHtml(root.before, root.beforeChanged, false)
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 15
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }

        RowLayout {
            visible: root.after.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 6
            Label {
                objectName: "stylesSuggestionArrow"
                text: "→"
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
                color: theme.colors.accentText || theme.accent
                font.pixelSize: 15
                Accessible.ignored: true
            }
            Text {
                objectName: "stylesSuggestionAfter"
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                textFormat: Text.RichText
                text: root.markedHtml(root.after, root.afterChanged, true)
                color: theme.foreground
                font.pixelSize: 15
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
        }
    }
}
