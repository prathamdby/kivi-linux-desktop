import QtQuick
import QtQuick.Controls
import ".."

Row {
    id: root
    objectName: "Record.Offline"
    spacing: 6

    property string hint: "Takes stay on this PC. Retry them when you\u2019re back online."

    readonly property color ink: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property string glyphPaths: "M3.5 3.5l17 17|M8.6 15.4a5 5 0 0 1 5.6-.75M5.2 12a10 10 0 0 1 4.1-2.2M18.8 12a10 10 0 0 0-2.4-1.6M2 8.5a15 15 0 0 1 3.6-2.3M22 8.5a15 15 0 0 0-11.4-3.8"

    Accessible.role: Accessible.StaticText
    Accessible.name: "Offline"
    Accessible.description: hint

    function readNumber(source, index) {
        let i = index;
        const n = source.length;
        while (i < n && (source[i] === " " || source[i] === "," || source[i] === "\n" || source[i] === "\t"))
            i++;
        if (i >= n)
            return null;
        const start = i;
        if (source[i] === "+" || source[i] === "-")
            i++;
        let sawDigit = false;
        let sawDot = false;
        while (i < n) {
            const ch = source[i];
            if (ch >= "0" && ch <= "9") {
                sawDigit = true;
                i++;
                continue;
            }
            if (ch === "." && !sawDot) {
                sawDot = true;
                i++;
                continue;
            }
            break;
        }
        if (!sawDigit)
            return null;
        return { value: parseFloat(source.slice(start, i)), index: i };
    }

    function addArc(ctx, x1, y1, rx, ry, phiDeg, large, sweep, x2, y2) {
        if (rx === 0 || ry === 0) {
            ctx.lineTo(x2, y2);
            return;
        }
        const phi = phiDeg * Math.PI / 180;
        const sinPhi = Math.sin(phi);
        const cosPhi = Math.cos(phi);
        let rxAbs = Math.abs(rx);
        let ryAbs = Math.abs(ry);
        const dx = (x1 - x2) / 2;
        const dy = (y1 - y2) / 2;
        const x1p = cosPhi * dx + sinPhi * dy;
        const y1p = -sinPhi * dx + cosPhi * dy;
        const lambda = (x1p * x1p) / (rxAbs * rxAbs) + (y1p * y1p) / (ryAbs * ryAbs);
        if (lambda > 1) {
            const grown = Math.sqrt(lambda);
            rxAbs *= grown;
            ryAbs *= grown;
        }
        const sign = large === sweep ? -1 : 1;
        const num = rxAbs * rxAbs * ryAbs * ryAbs - rxAbs * rxAbs * y1p * y1p - ryAbs * ryAbs * x1p * x1p;
        const den = rxAbs * rxAbs * y1p * y1p + ryAbs * ryAbs * x1p * x1p;
        const coef = sign * Math.sqrt(Math.max(0, num / den));
        const cxp = coef * (rxAbs * y1p) / ryAbs;
        const cyp = coef * -(ryAbs * x1p) / rxAbs;
        const cx = cosPhi * cxp - sinPhi * cyp + (x1 + x2) / 2;
        const cy = sinPhi * cxp + cosPhi * cyp + (y1 + y2) / 2;
        function turn(ux, uy, vx, vy) {
            const dot = ux * vx + uy * vy;
            const len = Math.hypot(ux, uy) * Math.hypot(vx, vy) || 1;
            let angle = Math.acos(Math.max(-1, Math.min(1, dot / len)));
            if (ux * vy - uy * vx < 0)
                angle = -angle;
            return angle;
        }
        const theta1 = turn(1, 0, (x1p - cxp) / rxAbs, (y1p - cyp) / ryAbs);
        let delta = turn((x1p - cxp) / rxAbs, (y1p - cyp) / ryAbs, (-x1p - cxp) / rxAbs, (-y1p - cyp) / ryAbs);
        if (!sweep && delta > 0)
            delta -= Math.PI * 2;
        if (sweep && delta < 0)
            delta += Math.PI * 2;
        const steps = Math.max(8, Math.ceil(Math.abs(delta) / (Math.PI / 16)));
        for (let step = 1; step <= steps; ++step) {
            const t = theta1 + delta * (step / steps);
            const ex = rxAbs * Math.cos(t);
            const ey = ryAbs * Math.sin(t);
            ctx.lineTo(cx + cosPhi * ex - sinPhi * ey, cy + sinPhi * ex + cosPhi * ey);
        }
    }

    function tracePath(ctx, source, scale) {
        let i = 0;
        let cmd = "";
        let x = 0;
        let y = 0;
        const n = source.length;
        while (i < n) {
            while (i < n && (source[i] === " " || source[i] === "," || source[i] === "\n" || source[i] === "\t"))
                i++;
            if (i >= n)
                break;
            const ch = source[i];
            if ((ch >= "A" && ch <= "Z") || (ch >= "a" && ch <= "z")) {
                cmd = ch;
                i++;
            }
            if (!cmd)
                break;
            if (cmd === "M" || cmd === "m") {
                const nx = readNumber(source, i);
                const ny = nx ? readNumber(source, nx.index) : null;
                if (!ny)
                    break;
                i = ny.index;
                x = cmd === "m" ? x + nx.value : nx.value;
                y = cmd === "m" ? y + ny.value : ny.value;
                ctx.moveTo(x * scale, y * scale);
                cmd = cmd === "m" ? "l" : "L";
                continue;
            }
            if (cmd === "L" || cmd === "l") {
                const nx = readNumber(source, i);
                const ny = nx ? readNumber(source, nx.index) : null;
                if (!ny)
                    break;
                i = ny.index;
                x = cmd === "l" ? x + nx.value : nx.value;
                y = cmd === "l" ? y + ny.value : ny.value;
                ctx.lineTo(x * scale, y * scale);
                continue;
            }
            if (cmd === "H" || cmd === "h") {
                const nx = readNumber(source, i);
                if (!nx)
                    break;
                i = nx.index;
                x = cmd === "h" ? x + nx.value : nx.value;
                ctx.lineTo(x * scale, y * scale);
                continue;
            }
            if (cmd === "V" || cmd === "v") {
                const ny = readNumber(source, i);
                if (!ny)
                    break;
                i = ny.index;
                y = cmd === "v" ? y + ny.value : ny.value;
                ctx.lineTo(x * scale, y * scale);
                continue;
            }
            if (cmd === "A" || cmd === "a") {
                const rx = readNumber(source, i);
                const ry = rx ? readNumber(source, rx.index) : null;
                const rot = ry ? readNumber(source, ry.index) : null;
                const large = rot ? readNumber(source, rot.index) : null;
                const sweep = large ? readNumber(source, large.index) : null;
                const dx = sweep ? readNumber(source, sweep.index) : null;
                const dy = dx ? readNumber(source, dx.index) : null;
                if (!dy)
                    break;
                i = dy.index;
                const x2 = cmd === "a" ? x + dx.value : dx.value;
                const y2 = cmd === "a" ? y + dy.value : dy.value;
                addArc(ctx, x * scale, y * scale, rx.value * scale, ry.value * scale, rot.value, large.value !== 0,
                       sweep.value !== 0, x2 * scale, y2 * scale);
                x = x2;
                y = y2;
                continue;
            }
            break;
        }
    }

    function paintGlyph(ctx, size) {
        const scale = size / 24;
        const stem = 1.2;
        const density = 1.0;
        ctx.clearRect(0, 0, size, size);
        ctx.strokeStyle = root.ink;
        ctx.fillStyle = root.ink;
        ctx.lineWidth = stem * density;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";
        ctx.beginPath();
        const paths = root.glyphPaths.split("|");
        for (let p = 0; p < paths.length; ++p)
            tracePath(ctx, paths[p], scale);
        ctx.stroke();
        const radius = stem * density * 0.8;
        ctx.beginPath();
        ctx.arc(12 * scale, 19 * scale, radius, 0, Math.PI * 2);
        ctx.fill();
    }

    Canvas {
        id: mark
        objectName: "recordOfflineIcon"
        width: 16
        height: 16
        anchors.verticalCenter: parent.verticalCenter
        onPaint: root.paintGlyph(getContext("2d"), width)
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

    onInkChanged: mark.requestPaint()

    HoverHandler { id: hover }
    ToolTip.text: hint
    ToolTip.visible: hover.hovered
}
