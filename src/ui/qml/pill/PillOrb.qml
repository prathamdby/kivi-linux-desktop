import QtQuick
import "PillLook.js" as PillLook

Item {
    id: root

    property real pillScale: 1.3
    property bool talking: false
    property bool live: false
    property real micLevel: 0
    property string accent: "paper"
    property real waveSpeed: 24
    property bool hovered: false
    property bool pressed: false
    property string sign: ""
    property bool reduceMotion: false
    property bool light: theme.light

    readonly property real uiScale: PillLook.clampScale(pillScale)
    readonly property real restWidth: 39 * uiScale
    readonly property real restHeight: 15 * uiScale
    readonly property real restRadius: 7.5 * uiScale
    readonly property real takeWidth: 57 * uiScale
    readonly property real takeHeight: 18 * uiScale
    readonly property real takeRadius: 9 * uiScale
    readonly property real waveSlotMs: PillLook.waveSlotMs(waveSpeed)
    readonly property color waveColor: (talking && !live) ? PillLook.processingColor()
                                                         : PillLook.accentColor(accent)
    readonly property bool animationRunning: pulse.running

    property real pop: (talking || hovered) ? 1 : 0
    property real eyeOpen: talking ? 1 : 0
    property var waveHistory: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property real waveSlot: -1
    property real wavePhase: 0
    property real waveSum: 0
    property real waveCount: 0
    property real wavePeak: 0
    property real lastVoiceHeight: 0
    property real freezeAt: 0

    implicitWidth: Math.round(57 * uiScale) + 16
    implicitHeight: Math.round(18 * uiScale) + 16

    Behavior on pop {
        enabled: !root.reduceMotion
        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
    }
    Behavior on eyeOpen {
        enabled: !root.reduceMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    function accentColorFor(name) {
        return PillLook.accentColor(name);
    }

    function resetWave() {
        waveHistory = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
        waveSlot = -1;
        wavePhase = 0;
        waveSum = 0;
        waveCount = 0;
        wavePeak = 0;
        lastVoiceHeight = 0;
        canvas.requestPaint();
    }

    function advanceWave(now) {
        if (!live)
            return;
        const slot = Math.floor(now / waveSlotMs);
        if (slot !== waveSlot) {
            const next = waveHistory.slice(1);
            next.push(0);
            waveHistory = next;
            waveSlot = slot;
            waveSum = 0;
            waveCount = 0;
            wavePeak = 0;
        }
        const height = PillLook.voiceHeight(micLevel);
        waveSum += height;
        waveCount += 1;
        wavePeak = Math.max(wavePeak, height);
        lastVoiceHeight = (wavePeak + waveSum / waveCount) / 2;
        const next = waveHistory.slice();
        next[next.length - 1] = lastVoiceHeight;
        waveHistory = next;
        wavePhase = (now - slot * waveSlotMs) / waveSlotMs;
    }

    function capsulePath(ctx, cx, cy, w, h) {
        const r = Math.min(w, h) / 2;
        const x = cx - w / 2;
        const y = cy - h / 2;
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

    function drawHairline(ctx, s, height, baseX, opacity) {
        if (opacity <= 0.001)
            return;
        ctx.save();
        ctx.beginPath();
        ctx.rect(baseX - 23 * s, -height / 2, 46 * s, height);
        ctx.clip();
        const color = PillLook.accentColor(accent);
        const count = waveHistory.length;
        for (let i = 0; i < count; ++i) {
            const sample = Math.max(0, Math.min(1, waveHistory[count - 1 - i] || 0));
            const offset = 21.5 - (wavePhase + i) * 3.6;
            const thickness = (1.3 + 0.4 * (1 - Math.min(1, sample * 6))) * s;
            const edge = Math.abs(offset) > 16
                         ? Math.max(0.35, 1 - (Math.abs(offset) - 16) / 6 * 0.65) : 1;
            const barHeight = thickness + (height - 7 * s - thickness) * sample;
            if (barHeight <= 0)
                continue;
            ctx.fillStyle = PillLook.rgba(color, edge * opacity);
            capsulePath(ctx, baseX + offset * s, 0, thickness, barHeight);
            ctx.fill();
        }
        ctx.restore();
    }

    function drawQuiet(ctx, s, height, baseX, opacity) {
        if (opacity <= 0.001)
            return;
        const voice = lastVoiceHeight;
        const color = PillLook.processingColor();
        const freezeSec = freezeAt > 0 ? freezeAt / 1000 : 0;
        const barW = 2.6 * s;
        for (let i = 0; i < 7; ++i) {
            const phase = Math.abs(Math.sin(freezeSec * (2.6 + 1.1 * PillLook.barSeeds[i])
                                            + PillLook.barPhases[i]));
            const amount = voice * PillLook.quietShape[i] * (0.62 + 0.38 * phase);
            const barH = barW + (height - 7 * s - barW) * amount;
            const cx = baseX + (-18.0 + 6.0 * i) * s;
            ctx.fillStyle = PillLook.rgba(color, PillLook.edgeDim[i] * opacity);
            capsulePath(ctx, cx, 0, barW, barH);
            ctx.fill();
        }
    }

    function drawSign(ctx, name, cx, cy, size) {
        const k = size / 24;
        ctx.save();
        ctx.translate(cx - size / 2, cy - size / 2);
        ctx.scale(k, k);
        ctx.strokeStyle = PillLook.rgba("#E05C32", 1);
        ctx.lineWidth = 2.4;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";
        if (name === "offline") {
            ctx.beginPath();
            let centerY = 9.6 + Math.sqrt(12.5 * 12.5 - 8.5 * 8.5);
            ctx.arc(12, centerY, 12.5,
                    Math.atan2(9.6 - centerY, 3.5 - 12), Math.atan2(9.6 - centerY, 20.5 - 12));
            ctx.stroke();
            ctx.beginPath();
            centerY = 13.1 + Math.sqrt(7.6 * 7.6 - 5.2 * 5.2);
            ctx.arc(12, centerY, 7.6,
                    Math.atan2(13.1 - centerY, 6.8 - 12), Math.atan2(13.1 - centerY, 17.2 - 12));
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(12, 18);
            ctx.lineTo(12.1, 18);
            ctx.stroke();
        } else {
            capsulePath(ctx, 12, 8.25, 6, 11.5);
            ctx.stroke();
            ctx.beginPath();
            ctx.arc(12, 11, 6.5, 0, Math.PI);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(12, 17.5);
            ctx.lineTo(12, 20.5);
            ctx.stroke();
        }
        ctx.beginPath();
        ctx.moveTo(4, 4);
        ctx.lineTo(20, 20);
        ctx.stroke();
        ctx.restore();
    }

    function paint(ctx, w, h) {
        ctx.reset();
        if (w <= 0 || h <= 0)
            return;
        const s = uiScale;
        const extra = sign !== "" ? 16 * s : 0;
        const baseW = restWidth + (takeWidth - restWidth) * pop;
        const bodyW = baseW + extra;
        const bodyH = restHeight + (takeHeight - restHeight) * pop;
        const px = w / 2;
        const cy = h / 2;
        const press = pressed ? 0.95 : 1;

        ctx.save();
        ctx.translate(px, cy);
        ctx.scale(press, press);
        const shadowAlpha = light ? 0.2 : 0.34;
        for (let i = 3; i >= 1; --i) {
            const expand = 3.5 * i / 3;
            ctx.fillStyle = PillLook.rgba("#000000", shadowAlpha * 0.22);
            capsulePath(ctx, 0, 1.25, bodyW + expand * 2, bodyH + expand * 2);
            ctx.fill();
        }

        const solid = hovered || pressed;
        ctx.fillStyle = PillLook.rgba("#0C0E0D", solid ? 1.0 : 0.72);
        capsulePath(ctx, 0, 0, bodyW, bodyH);
        ctx.fill();

        ctx.save();
        capsulePath(ctx, 0, 0, bodyW, bodyH);
        ctx.clip();

        const baseX = -extra / 2;
        const breath = 0.5 + 0.5 * Math.sin(Date.now() / 1000 * 2.41660973353061);
        const faceAmount = talking ? pop : 0;
        const eyeOpacity = (0.7 + 0.3 * breath) * (1 - faceAmount);
        if (eyeOpacity > 0.001) {
            const eyeScale = 0.9 + 0.2 * breath;
            const eyeW = 5.4 * s;
            const eyeH = (1.8 + 3.6 * eyeOpen) * s;
            const spacing = 9.3 * s;
            ctx.save();
            ctx.translate(baseX, 0);
            ctx.scale(eyeScale, eyeScale);
            ctx.fillStyle = PillLook.rgba("#F6F3EA", eyeOpacity);
            capsulePath(ctx, -(spacing / 2 + eyeW / 2), 0, eyeW, eyeH);
            ctx.fill();
            capsulePath(ctx, spacing / 2 + eyeW / 2, 0, eyeW, eyeH);
            ctx.fill();
            ctx.restore();
        }

        if (talking) {
            if (live)
                drawHairline(ctx, s, bodyH, baseX, pop);
            else
                drawQuiet(ctx, s, bodyH, baseX, pop);
        }

        if (sign === "mic") {
            drawSign(ctx, "mic", bodyW / 2 - 8 * s - 3, 0, 9.5 * s * 1.25);
        } else if (sign === "offline") {
            drawSign(ctx, "offline", bodyW / 2 - 8 * s - 3, 0, 10 * s * 1.25);
        }
        ctx.restore();

        const gradient = ctx.createLinearGradient(0, -bodyH / 2, 0, bodyH / 2);
        gradient.addColorStop(0, PillLook.rgba("#E2E8ED", solid ? 0.2 : 0.17));
        gradient.addColorStop(0.5, PillLook.rgba("#E2E8ED", solid ? 0.16 : 0.13));
        gradient.addColorStop(1, PillLook.rgba("#E2E8ED", solid ? 0.18 : 0.15));
        ctx.strokeStyle = gradient;
        ctx.lineWidth = 1;
        capsulePath(ctx, 0, 0, bodyW - 1, bodyH - 1);
        ctx.stroke();
        ctx.restore();
    }

    onTalkingChanged: {
        resetWave();
        canvas.requestPaint();
    }
    onLiveChanged: {
        freezeAt = live ? 0 : Date.now();
        canvas.requestPaint();
    }
    onMicLevelChanged: canvas.requestPaint()
    onUiScaleChanged: canvas.requestPaint()
    onAccentChanged: canvas.requestPaint()
    onWaveSpeedChanged: canvas.requestPaint()
    onHoveredChanged: canvas.requestPaint()
    onPressedChanged: canvas.requestPaint()
    onSignChanged: canvas.requestPaint()
    onLightChanged: canvas.requestPaint()
    onPopChanged: canvas.requestPaint()
    onEyeOpenChanged: canvas.requestPaint()

    Component.onCompleted: resetWave()

    Timer {
        id: pulse
        interval: 33
        repeat: true
        running: root.visible && root.opacity > 0
        onTriggered: {
            root.advanceWave(Date.now());
            canvas.requestPaint();
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: root.paint(getContext("2d"), width, height)
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }
}
