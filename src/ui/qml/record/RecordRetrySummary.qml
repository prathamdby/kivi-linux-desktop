import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Rounded failed-tint card shown above Recent rows when failed takes can be
// retried (Windows Record.RetrySummary).
Rectangle {
    id: root
    objectName: "Record.RetrySummary"

    property int count: 0
    property bool open: false
    property bool offline: false
    property string title: indianNumber(count) + " " + (count === 1 ? "take to retry" : "takes to retry")
    property string line: offline ? "Retry when you’re back online." : "Kivi kept what you said."
    property string toggleTitle: open ? "Hide" : (count === 1 ? "View" : "View all")
    property string accessibleName: title + ". " + line
    property string toggleAccessibleName: toggleTitle
    property string toggleDescription: title

    signal toggled(bool open)

    function indianNumber(n) {
        var s = String(Math.max(0, Math.floor(n)));
        if (s.length <= 3)
            return s;
        var last3 = s.slice(-3);
        var rest = s.slice(0, -3);
        rest = rest.replace(/\B(?=(\d{2})+(?!\d))/g, ",");
        return rest + "," + last3;
    }

    visible: count > 0
    implicitHeight: content.implicitHeight + 20
    radius: 10
    color: {
        var danger = theme.colors.danger || theme.colors.red || theme.colors.error || "#c0392b";
        return Qt.rgba(danger.r, danger.g, danger.b, 0.06);
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggled(!root.open)
    }

    RowLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.topMargin: 10
        spacing: 0

        Item {
            Layout.preferredWidth: 28
            Layout.preferredHeight: 24
            Layout.alignment: Qt.AlignVCenter
            RecordIcon {
                anchors.centerIn: parent
                name: "retry"
                size: 18
                color: theme.colors.danger || theme.colors.red || theme.colors.error || "#c0392b"
            }
        }
        Item { Layout.preferredWidth: 14 }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 2

            Text {
                Layout.fillWidth: true
                objectName: "RetrySummaryTitle"
                text: root.title
                color: theme.colors.foreground || theme.foreground
                font.pixelSize: 15
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            Text {
                Layout.fillWidth: true
                objectName: "RetrySummaryLine"
                text: root.line
                color: theme.colors.inkSecondary || theme.muted || theme.foreground
                font.pixelSize: 15
                elide: Text.ElideRight
                maximumLineCount: 1
            }
        }

        Item { Layout.preferredWidth: 14 }

        RecordSmallButton {
            objectName: "Record.RetrySummary.Toggle"
            Layout.alignment: Qt.AlignVCenter
            text: root.toggleTitle
            ghost: true
            accessibleName: root.toggleAccessibleName
            accessibleDescription: root.toggleDescription
            onClicked: root.toggled(!root.open)
        }
    }

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.description: open ? "expanded" : "collapsed"
}
