import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "ShortcutsPage.NoMatch"
    implicitWidth: 640
    implicitHeight: body.implicitHeight

    property string query: ""
    property bool atLimit: false
    property string mode: "nomatch"

    function shortText(value, limit) {
        const parts = String(value || "").trim().split(/[\s\u000b\u000c\u0085\u2028\u2029]+/).filter(function(part) {
            return part.length > 0;
        });
        const collapsed = parts.join(" ");
        if (collapsed.length <= limit)
            return collapsed;
        return collapsed.substring(0, Math.max(0, limit - 1)).trim() + "…";
    }

    readonly property string titleText: "No shortcuts match “" + shortText(query, 48) + "”"
    readonly property string subtitleText: "Check the spelling, or add it as a new shortcut."
    readonly property string addText: "Add “" + shortText(query, 32) + "”"

    signal addRequested(string query)
    signal retryRequested()

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 8

        Item {
            visible: root.mode === "loading"
            objectName: "ShortcutsPage.SearchLoading"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            BusyIndicator {
                anchors.fill: parent
                running: root.mode === "loading"
            }
        }

        RowLayout {
            visible: root.mode === "failed"
            Layout.fillWidth: true
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: "We couldn’t load more shortcuts."
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "ShortcutsPage.LoadMoreRetry"
                text: "Try again"
                flat: true
                Accessible.name: "Try again"
                onClicked: root.retryRequested()
            }
        }

        ColumnLayout {
            visible: root.mode === "nomatch"
            Layout.fillWidth: true
            spacing: 8
            Item {
                objectName: "shortcutsNoMatchSearchMark"
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 44
                implicitHeight: 44
                Rectangle {
                    anchors.fill: parent
                    radius: 22
                    color: theme.colors.surface2 || theme.colors.surface1 || theme.background
                }
                Canvas {
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.reset();
                        ctx.strokeStyle = theme.colors.inkSecondary || theme.colors.muted || theme.foreground;
                        ctx.lineWidth = 1.75;
                        ctx.lineCap = "round";
                        ctx.scale(width / 24, height / 24);
                        ctx.beginPath();
                        ctx.arc(11, 11, 6.5, 0, Math.PI * 2);
                        ctx.moveTo(16, 16);
                        ctx.lineTo(20.5, 20.5);
                        ctx.stroke();
                    }
                    Component.onCompleted: requestPaint()
                }
            }
            Label {
                objectName: "shortcutsNoMatchTitle"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.titleText
                color: theme.foreground
                font.pixelSize: 16
                font.family: theme.displayFont
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "shortcutsNoMatchSubtitle"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.subtitleText
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "ShortcutsPage.NoMatchAdd"
                visible: !root.atLimit
                Layout.alignment: Qt.AlignHCenter
                text: root.addText
                Accessible.name: root.addText
                ToolTip.text: "Add it  Enter"
                ToolTip.visible: hoverNoMatchAdd.hovered
                HoverHandler { id: hoverNoMatchAdd }
                onClicked: root.addRequested(root.query.trim())
            }
        }
    }
}
