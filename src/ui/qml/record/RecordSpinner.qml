import QtQuick

// Indeterminate busy indicator used while Retry all or a single retry runs.
Item {
    id: root

    property real diameter: 14
    property color color: theme.colors.inkSecondary || theme.muted || theme.foreground
    property bool running: true
    property bool reduceMotion: false

    implicitWidth: diameter
    implicitHeight: diameter

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        rotation: 0

        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.strokeStyle = root.color.toString();
            ctx.lineWidth = 1.7;
            ctx.lineCap = "round";
            ctx.beginPath();
            ctx.arc(width / 2, height / 2, Math.max(2, width / 2 - 1.5), 0, Math.PI * 1.45);
            ctx.stroke();
        }
    }

    RotationAnimator {
        target: canvas
        from: 0
        to: 360
        duration: 900
        loops: Animation.Infinite
        running: root.running && !root.reduceMotion && root.visible
    }

    onColorChanged: canvas.requestPaint()
    Connections {
        target: theme
        function onChanged() { canvas.requestPaint(); }
    }
}
