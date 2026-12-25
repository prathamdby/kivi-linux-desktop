import QtQuick

// The record screen's one visual moment: live microphone hairline bars,
// quiet at rest, lit only while Kivi is capturing speech.
Item {
    id: root

    property real level: 0
    property bool active: false
    property bool frozen: false
    property var history: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]

    function voiceHeight(raw) {
        const clamped = Math.max(0, Math.min(1, (raw - 0.175) / 0.35));
        return Math.sqrt(clamped);
    }

    function reset() {
        history = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                   0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
        canvas.requestPaint();
    }

    function tick() {
        const next = history.slice(1);
        next.push(voiceHeight(level));
        history = next;
        canvas.requestPaint();
    }

    onActiveChanged: {
        if (active)
            waveTimer.restart();
        else if (!frozen)
            reset();
    }

    onFrozenChanged: {
        if (!frozen && !active)
            reset();
    }

    onLevelChanged: {
        if (!waveTimer.running)
            canvas.requestPaint();
    }

    Connections {
        target: theme
        function onChanged() {
            canvas.requestPaint();
        }
    }

    Timer {
        id: waveTimer
        interval: 50
        repeat: true
        running: root.active
        onTriggered: root.tick()
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            if (width <= 0 || height <= 0)
                return;

            const bars = root.history.length;
            const gap = Math.min(12, width / (bars + 1));
            const step = gap;
            const startX = (width - step * (bars - 1)) / 2;
            const centerY = height / 2;
            const lit = root.active || root.frozen;

            ctx.lineWidth = 2;
            ctx.lineCap = "round";
            ctx.strokeStyle = lit
                ? theme.accent
                : (theme.colors.inkTertiary || theme.colors.border2 || theme.colors.selection);

            for (let i = 0; i < bars; ++i) {
                const value = root.history[i] || 0;
                const amplitude = lit ? 4 + value * Math.max(8, height - 24) : 4;
                const x = startX + i * step;
                ctx.beginPath();
                ctx.moveTo(x, centerY - amplitude / 2);
                ctx.lineTo(x, centerY + amplitude / 2);
                ctx.stroke();
            }
        }
    }
}
