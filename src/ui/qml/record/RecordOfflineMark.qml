import QtQuick
import QtQuick.Controls
import ".."

Row {
    id: root
    objectName: "Record.Offline"
    spacing: 6

    property string hint: "Takes stay on this PC. Retry them when you\u2019re back online."

    readonly property color ink: theme.colors.inkSecondary || theme.colors.muted || theme.foreground

    Accessible.role: Accessible.StaticText
    Accessible.name: "Offline"
    Accessible.description: hint

    Canvas {
        id: mark
        objectName: "recordOfflineIcon"
        width: 16
        height: 16
        anchors.verticalCenter: parent.verticalCenter
        onPaint: {
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.strokeStyle = root.ink;
            ctx.lineWidth = 1.5;
            ctx.beginPath();
            ctx.arc(8, 8, 5.5, 0, Math.PI * 2);
            ctx.moveTo(4.2, 11.8);
            ctx.lineTo(11.8, 4.2);
            ctx.stroke();
        }
        Component.onCompleted: requestPaint()
        onWidthChanged: requestPaint()
    }

    Label {
        objectName: "recordOfflineText"
        text: "Offline"
        color: root.ink
        font.pixelSize: 13
        anchors.verticalCenter: parent.verticalCenter
        Accessible.ignored: true
    }

    HoverHandler { id: hover }
    ToolTip.text: hint
    ToolTip.visible: hover.hovered
}
