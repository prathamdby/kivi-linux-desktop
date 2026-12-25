import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T

// One take or clipboard entry. Clicking it copies the text.
T.Button {
    id: control

    // A row as tray_rows.h describes it.
    property var row: ({})
    // {text, error, fading} while a click on this row is being answered.
    property var ack: undefined
    property bool topRule: false
    property string focusKey: row.key

    readonly property bool empty: row.empty === true
    readonly property bool unrecoverable: row.unrecoverable === true
    readonly property string ackText: ack ? ack.text : row.retried === true ? "retried" : ""
    readonly property string label: empty ? row.preview
                                          : "copy take from %1: %2".arg(row.app || "kivi").arg(row.text)
    readonly property string tip: empty ? row.preview : "copy take"

    implicitWidth: implicitContentWidth
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    leftPadding: 6
    rightPadding: 6
    topPadding: 7
    bottomPadding: 7
    enabled: !empty
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: label
    Accessible.description: tip
    ToolTip.visible: hovered && !empty
    ToolTip.text: tip
    ToolTip.delay: 500
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    onAckTextChanged: if (ack && ackText.length > 0) answer.Accessible.announce(ackText, Accessible.Polite)

    contentItem: RowLayout {
        spacing: 0

        Item {
            Layout.preferredWidth: 14
            Layout.preferredHeight: 14
            Layout.rightMargin: 9
            opacity: control.hovered ? 1 : 0.9

            Image {
                id: appIcon
                anchors.fill: parent
                source: control.row.iconSource || ""
                sourceSize: Qt.size(28, 28)
                visible: status === Image.Ready
            }
            TrayGlyph {
                anchors.fill: parent
                kind: "app"
                visible: !appIcon.visible
            }
        }
        Text {
            Layout.fillWidth: true
            text: control.row.preview || ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            maximumLineCount: 1
            font.family: theme.readingFont
            font.pixelSize: 13
            font.weight: control.unrecoverable ? Font.Medium : Font.DemiBold
            font.italic: control.unrecoverable
            color: control.unrecoverable ? theme.colors.inkTertiary
                   : control.hovered ? theme.foreground : theme.colors.inkSecondary
        }
        Text {
            id: answer
            objectName: "TrayLedgerView.CopyAck"
            Layout.leftMargin: 9
            visible: control.ackText.length > 0
            text: control.ackText
            font.family: theme.displayFont
            font.pixelSize: 11
            color: control.ack && control.ack.error ? theme.colors.stateError : theme.accent
            opacity: control.ack && control.ack.fading ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 150 } }
        }
    }

    background: Item {
        Rectangle {
            width: parent.width
            height: 1
            visible: control.topRule
            color: theme.colors.hairline
        }
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: control.topRule ? 1 : 0
            radius: 4
            color: theme.colors.accentWash
            opacity: control.hovered && control.enabled ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
        }
        Rectangle {
            anchors.fill: parent
            radius: 4
            color: "transparent"
            border.width: 1
            border.color: theme.accent
            visible: control.visualFocus
        }
    }
}
