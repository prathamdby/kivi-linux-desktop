import QtQuick

// Small single-colour icons for the help surfaces, drawn on a 16 unit grid.
Item {
    id: root

    property string name: "spark"
    property real size: 16
    property color color: theme.foreground
    property real strokeWidth: 1.5

    implicitWidth: size
    implicitHeight: size

    Canvas {
        id: canvas
        width: root.size
        height: root.size
        antialiasing: true
        Accessible.ignored: true

        function roundRect(ctx, x, y, w, h, r) {
            ctx.beginPath();
            ctx.moveTo(x + r, y);
            ctx.lineTo(x + w - r, y);
            ctx.quadraticCurveTo(x + w, y, x + w, y + r);
            ctx.lineTo(x + w, y + h - r);
            ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
            ctx.lineTo(x + r, y + h);
            ctx.quadraticCurveTo(x, y + h, x, y + h - r);
            ctx.lineTo(x, y + r);
            ctx.quadraticCurveTo(x, y, x + r, y);
            ctx.closePath();
        }

        function sparkle(ctx, cx, cy, rx, ry) {
            ctx.beginPath();
            ctx.moveTo(cx, cy - ry);
            ctx.quadraticCurveTo(cx + rx * 0.18, cy - ry * 0.18, cx + rx, cy);
            ctx.quadraticCurveTo(cx + rx * 0.18, cy + ry * 0.18, cx, cy + ry);
            ctx.quadraticCurveTo(cx - rx * 0.18, cy + ry * 0.18, cx - rx, cy);
            ctx.quadraticCurveTo(cx - rx * 0.18, cy - ry * 0.18, cx, cy - ry);
            ctx.closePath();
            ctx.fill();
        }

        function gear(ctx) {
            ctx.beginPath();
            ctx.arc(8, 8, 2.4, 0, Math.PI * 2);
            ctx.stroke();
            for (var i = 0; i < 8; ++i) {
                var angle = i * Math.PI / 4;
                ctx.beginPath();
                ctx.moveTo(8 + Math.cos(angle) * 4.3, 8 + Math.sin(angle) * 4.3);
                ctx.lineTo(8 + Math.cos(angle) * 6.4, 8 + Math.sin(angle) * 6.4);
                ctx.stroke();
            }
        }

        function chat(ctx) {
            roundRect(ctx, 1.8, 2.4, 12.4, 9.2, 3);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(4.4, 11.4);
            ctx.lineTo(4.4, 14.2);
            ctx.lineTo(7.6, 11.4);
            ctx.closePath();
            ctx.fill();
            ctx.beginPath();
            ctx.arc(5.5, 7, 0.85, 0, Math.PI * 2);
            ctx.arc(8, 7, 0.85, 0, Math.PI * 2);
            ctx.arc(10.5, 7, 0.85, 0, Math.PI * 2);
            ctx.fill();
        }

        function envelope(ctx) {
            roundRect(ctx, 1.8, 3.6, 12.4, 8.8, 1.6);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(2.6, 4.8);
            ctx.lineTo(8, 8.8);
            ctx.lineTo(13.4, 4.8);
            ctx.stroke();
        }

        function retry(ctx) {
            ctx.beginPath();
            ctx.arc(8, 8, 4.8, -Math.PI * 0.25, Math.PI * 1.35, false);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(11.3, 4.7);
            ctx.lineTo(11.3, 7.5);
            ctx.moveTo(11.3, 4.7);
            ctx.lineTo(8.5, 4.7);
            ctx.stroke();
        }

        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.save();
            ctx.scale(width / 16, height / 16);
            ctx.strokeStyle = root.color;
            ctx.fillStyle = root.color;
            ctx.lineWidth = root.strokeWidth;
            ctx.lineCap = "round";
            ctx.lineJoin = "round";

            if (root.name === "spark") {
                sparkle(ctx, 6.6, 9.4, 5.4, 5.6);
                sparkle(ctx, 12.6, 3.5, 2.4, 2.5);
            } else if (root.name === "keys") {
                roundRect(ctx, 1.6, 4.2, 12.8, 8.2, 1.8);
                ctx.stroke();
                ctx.beginPath();
                for (var i = 0; i < 4; ++i) {
                    ctx.moveTo(4.2 + i * 2.5 + 0.7, 7.1);
                    ctx.arc(4.2 + i * 2.5, 7.1, 0.7, 0, Math.PI * 2);
                }
                ctx.fill();
                ctx.beginPath();
                ctx.moveTo(5.4, 10.1);
                ctx.lineTo(10.6, 10.1);
                ctx.stroke();
            } else if (root.name === "warn") {
                ctx.beginPath();
                ctx.moveTo(8, 1.8);
                ctx.lineTo(14.5, 13.3);
                ctx.quadraticCurveTo(15, 14.3, 13.8, 14.3);
                ctx.lineTo(2.2, 14.3);
                ctx.quadraticCurveTo(1, 14.3, 1.5, 13.3);
                ctx.closePath();
                ctx.stroke();
                ctx.beginPath();
                ctx.moveTo(8, 6.1);
                ctx.lineTo(8, 9.7);
                ctx.stroke();
                ctx.beginPath();
                ctx.arc(8, 12, 0.9, 0, Math.PI * 2);
                ctx.fill();
            } else if (root.name === "settings") {
                gear(ctx);
            } else if (root.name === "close") {
                ctx.beginPath();
                ctx.moveTo(4.2, 4.2);
                ctx.lineTo(11.8, 11.8);
                ctx.moveTo(11.8, 4.2);
                ctx.lineTo(4.2, 11.8);
                ctx.stroke();
            } else if (root.name === "retry") {
                retry(ctx);
            } else if (root.name === "slack") {
                chat(ctx);
            } else if (root.name === "outlook") {
                envelope(ctx);
            }
            ctx.restore();
        }
    }

    onColorChanged: canvas.requestPaint()
    onSizeChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()
}
