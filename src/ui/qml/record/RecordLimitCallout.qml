import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "Record.LimitCallout"
    implicitWidth: 640
    radius: Math.min(10, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.colors.surface2 || theme.background
    visible: message.length > 0
    implicitHeight: visible ? Math.max(40, body.implicitHeight + 20) : 0

    property string message: ""

    readonly property color ink: theme.colors.inkSecondary || theme.colors.muted || theme.foreground

    Accessible.role: Accessible.StaticText
    Accessible.name: message

    RowLayout {
        id: body
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        spacing: 10

        Canvas {
            id: gauge
            objectName: "recordLimitIcon"
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                ctx.strokeStyle = root.ink;
                ctx.fillStyle = root.ink;
                ctx.lineWidth = 1.5;
                ctx.beginPath();
                ctx.arc(8, 9, 6, Math.PI, 0);
                ctx.stroke();
                ctx.beginPath();
                ctx.moveTo(8, 9);
                ctx.lineTo(11.5, 5);
                ctx.stroke();
            }
            Component.onCompleted: requestPaint()
        }

        Label {
            id: text
            objectName: "recordLimitText"
            Layout.fillWidth: true
            text: root.message
            color: root.ink
            font.pixelSize: 13
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
    }
}
