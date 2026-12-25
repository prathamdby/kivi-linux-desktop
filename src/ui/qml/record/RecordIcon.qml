import QtQuick

// Small stroked glyphs drawn in code so the new Home surfaces do not depend
// on platform icon fonts or image assets.
Item {
    id: root

    property string name: ""
    property real size: 16
    property color color: theme.colors.foreground || theme.foreground
    property real strokeWidth: 1.53

    implicitWidth: size
    implicitHeight: size

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true

        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            var w = width;
            var h = height;
            var s = Math.min(w, h);
            var cx = w / 2;
            var cy = h / 2;
            ctx.strokeStyle = root.color.toString();
            ctx.fillStyle = root.color.toString();
            ctx.lineWidth = root.strokeWidth;
            ctx.lineCap = "round";
            ctx.lineJoin = "round";

            function line(x1, y1, x2, y2) {
                ctx.beginPath();
                ctx.moveTo(x1 * w, y1 * h);
                ctx.lineTo(x2 * w, y2 * h);
                ctx.stroke();
            }
            function poly(points) {
                ctx.beginPath();
                ctx.moveTo(points[0][0] * w, points[0][1] * h);
                for (var i = 1; i < points.length; ++i)
                    ctx.lineTo(points[i][0] * w, points[i][1] * h);
                ctx.stroke();
            }
            function arrowHead(x, y, dx, dy, len) {
                var n = Math.sqrt(dx * dx + dy * dy) || 1;
                dx /= n;
                dy /= n;
                var px = -dy;
                var py = dx;
                var bx = x - dx * len;
                var by = y - dy * len;
                ctx.beginPath();
                ctx.moveTo((bx + px * len * 0.6) * w, (by + py * len * 0.6) * h);
                ctx.lineTo(x * w, y * h);
                ctx.lineTo((bx - px * len * 0.6) * w, (by - py * len * 0.6) * h);
                ctx.stroke();
            }

            switch (root.name) {
            case "close":
                line(0.28, 0.28, 0.72, 0.72);
                line(0.72, 0.28, 0.28, 0.72);
                break;
            case "plus":
                line(0.5, 0.22, 0.5, 0.78);
                line(0.22, 0.5, 0.78, 0.5);
                break;
            case "check":
                poly([[0.22, 0.52], [0.42, 0.72], [0.78, 0.3]]);
                break;
            case "chevron-right":
                poly([[0.36, 0.22], [0.64, 0.5], [0.36, 0.78]]);
                break;
            case "chevron-left":
                poly([[0.64, 0.22], [0.36, 0.5], [0.64, 0.78]]);
                break;
            case "retry":
                ctx.beginPath();
                ctx.arc(cx, cy, s * 0.29, -Math.PI * 0.35, Math.PI * 1.25);
                ctx.stroke();
                var ang = -Math.PI * 0.35;
                var ax = cx + Math.cos(ang) * s * 0.29;
                var ay = cy + Math.sin(ang) * s * 0.29;
                poly([[ax - s * 0.03, ay - s * 0.16], [ax, ay], [ax + s * 0.16, ay - s * 0.05]]);
                break;
            case "copy":
                ctx.strokeRect(w * 0.36, h * 0.34, w * 0.38, h * 0.42);
                poly([[0.26, 0.62], [0.26, 0.22], [0.64, 0.22]]);
                break;
            case "share":
                line(0.5, 0.62, 0.5, 0.2);
                arrowHead(0.5, 0.18, 0, -1, 0.16);
                poly([[0.26, 0.5], [0.26, 0.8], [0.74, 0.8], [0.74, 0.5]]);
                break;
            case "gauge":
                ctx.beginPath();
                ctx.arc(cx, cy + s * 0.03, s * 0.34, Math.PI * 1.05, Math.PI * 1.95);
                ctx.stroke();
                line(0.5, 0.5, 0.68, 0.32);
                break;
            case "offline":
                ctx.beginPath();
                ctx.arc(cx, cy, s * 0.32, 0, Math.PI * 2);
                ctx.stroke();
                line(0.26, 0.74, 0.74, 0.26);
                break;
            case "exclaim":
                line(0.5, 0.24, 0.5, 0.56);
                ctx.beginPath();
                ctx.arc(cx, h * 0.75, Math.max(0.8, s * 0.055), 0, Math.PI * 2);
                ctx.fill();
                break;
            case "pen":
                poly([[0.25, 0.75], [0.32, 0.54], [0.66, 0.2], [0.8, 0.34], [0.46, 0.68], [0.25, 0.75]]);
                line(0.25, 0.82, 0.56, 0.82);
                break;
            case "spark":
                line(0.5, 0.15, 0.56, 0.44);
                line(0.56, 0.44, 0.85, 0.5);
                line(0.85, 0.5, 0.56, 0.56);
                line(0.56, 0.56, 0.5, 0.85);
                line(0.5, 0.85, 0.44, 0.56);
                line(0.44, 0.56, 0.15, 0.5);
                line(0.15, 0.5, 0.44, 0.44);
                line(0.44, 0.44, 0.5, 0.15);
                break;
            case "arrow-right":
                line(0.02, 0.5, 0.96, 0.5);
                poly([[0.72, 0.16], [0.98, 0.5], [0.72, 0.84]]);
                break;
            default:
                break;
            }
        }
    }

    onNameChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onStrokeWidthChanged: canvas.requestPaint()
    Connections {
        target: theme
        function onChanged() { canvas.requestPaint(); }
    }
}
