import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import ".."

Button {
    id: root
    objectName: "Record.RetryMoreInHistory"
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    implicitHeight: 28
    flat: true
    focusPolicy: Qt.TabFocus
    Material.roundedScale: theme.radius
    visible: moreCount > 0 || label.length > 0
    text: label.length > 0 ? label : (groupedCount(moreCount) + " more in History")
    Accessible.name: text

    function groupedCount(value) {
        const negative = value < 0;
        const digits = String(Math.abs(Math.trunc(value)));
        if (digits.length <= 3)
            return (negative ? "-" : "") + digits;
        const last = digits.slice(-3);
        let head = digits.slice(0, -3);
        let grouped = "";
        while (head.length > 2) {
            grouped = "," + head.slice(-2) + grouped;
            head = head.slice(0, -2);
        }
        return (negative ? "-" : "") + head + grouped + "," + last;
    }

    property int moreCount: 0
    property string label: ""

    signal moreRequested()

    contentItem: Label {
        text: root.text
        color: theme.foreground
        font.pixelSize: 13
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignLeft
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: Math.min(8, Math.max(0, theme.radius))
        color: hover.hovered ? (theme.colors.surface1 || theme.background) : "transparent"
    }
    HoverHandler { id: hover }
    onClicked: root.moreRequested()
}
