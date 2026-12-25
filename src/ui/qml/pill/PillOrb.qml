import QtQuick
import "PillLook.js" as PillLook

Item {
    id: root

    property real pillScale: 1.3
    property bool talking: false
    property bool speaking: false
    property bool warming: false
    property bool live: false
    property real micLevel: 0
    property string accent: "paper"
    property real waveSpeed: 24
    property bool hovered: false
    property bool pressed: false
    property string sign: ""
    property bool copyShown: false
    property bool copied: false
    property bool reduceMotion: false
    property bool pauseMotion: false
    property bool light: theme.light

    readonly property real uiScale: PillLook.clampScale(pillScale)
    readonly property real restWidth: 39 * uiScale
    readonly property real restHeight: 15 * uiScale
    readonly property real restRadius: 7.5 * uiScale
    readonly property real takeWidth: 57 * uiScale
    readonly property real takeHeight: 18 * uiScale
    readonly property real takeRadius: 9 * uiScale
    readonly property real waveSlotMs: PillLook.waveSlotMs(waveSpeed)
    readonly property color waveColor: (talking && !live && !speaking && !warming)
                                        ? PillLook.processingColor()
                                        : PillLook.accentColor(accent)
    readonly property bool animationRunning: pulse.running
    readonly property bool faceShown: talking || speaking || warming
    readonly property real signWidth: 16 * uiScale
    readonly property real copyWidth: 22 * uiScale
    readonly property real copyHoverWidth: 36 * uiScale
    readonly property real drawnBodyWidth: {
        let body = restWidth + (takeWidth - restWidth) * pop;
        if (copyShown)
            body += (30 * uiScale - takeWidth) * copyFocus * pop;
        return body + extraWidth;
    }
    readonly property real drawnBodyHeight: restHeight + (takeHeight - restHeight) * pop
    readonly property real signOpacity: signWidth <= 0 ? 0
                                       : Math.min(1, extraWidth / signWidth)
    readonly property real copyOpacity: copyWidth <= 0 ? 0
                                       : Math.min(1, extraWidth / copyWidth)

    signal copyRequested()

    property real pop: (faceShown || hovered) ? 1 : 0
    property real eyeOpen: faceShown ? 1 : 0
    property real extraWidth: 0
    property real copyFocus: 0
    property var waveHistory: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property real waveSlot: -1
    property real wavePhase: 0
    property real waveSum: 0
    property real waveCount: 0
    property real wavePeak: 0
    property real lastVoiceHeight: 0
    property real freezeAt: 0

    implicitWidth: Math.round((57 + 16) * uiScale) + 16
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

    function extraTarget() {
        if (copyShown)
            return copyWidth + (copyHoverWidth - copyWidth) * (hovered ? 1 : 0);
        if (sign === "mic" || sign === "offline")
            return signWidth;
        return 0;
    }

    function stepMotion(dtMs) {
        extraWidth = PillLook.easeToward(extraWidth, extraTarget(), dtMs, 0.05, reduceMotion);
        copyFocus = PillLook.easeToward(copyFocus, copyShown && hovered ? 1 : 0, dtMs, 0.0008,
                                         reduceMotion);
        canvas.requestPaint();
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

    function drawHairline(ctx, s, height, baseX, opacity, sweeping) {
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
            if (sweeping) {
                const rgb = PillLook.sweepRgb((waveSlot - i) / 5);
                ctx.fillStyle = "rgba(" + rgb[0] + ", " + rgb[1] + ", " + rgb[2] + ", "
                                + (edge * opacity) + ")";
            } else {
                ctx.fillStyle = PillLook.rgba(color, edge * opacity);
            }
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

    function drawWarmup(ctx, s, height, baseX, opacity) {
        if (opacity <= 0.001)
            return;
        const now = Date.now() / 1000;
        const voice = PillLook.voiceHeight(micLevel);
        const barW = 2.6 * s;
        const pulsed = barW * (1 + 0.09 * Math.sin(now * 2.45));
        for (let i = 0; i < 7; ++i) {
            const phase = Math.abs(Math.sin(now * (2.6 + 1.1 * PillLook.barSeeds[i])
                                            + PillLook.barPhases[i]));
            const amount = voice * PillLook.quietShape[i] * (0.62 + 0.38 * phase);
            let barH = barW + (height - 7 * s - barW) * amount;
            let width = barW;
            let alpha = 1;
            barH += (pulsed - barH);
            width += (pulsed - width);
            alpha += (0.9 - alpha);
            const cx = baseX + (-18.0 + 6.0 * i) * s;
            ctx.fillStyle = PillLook.rgba(PillLook.warmupColor(), alpha * opacity);
            capsulePath(ctx, cx, 0, width, barH);
            ctx.fill();
        }
    }

    function drawSign(ctx, name, cx, cy, size, alpha) {
        if (alpha <= 0.01)
            return;
        const k = size / 24;
        ctx.save();
        ctx.translate(cx - size / 2, cy - size / 2);
        ctx.scale(k, k);
        ctx.strokeStyle = PillLook.rgba("#E05C32", alpha);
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

    function drawCopyIcon(ctx, cx, cy, size, color, alpha, check) {
        if (alpha <= 0.01)
            return;
        ctx.save();
        ctx.translate(cx - size / 2, cy - size / 2);
        ctx.scale(size / 24, size / 24);
        ctx.strokeStyle = PillLook.rgba(color, alpha);
        ctx.lineWidth = 2.2;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";
        ctx.beginPath();
        if (check) {
            ctx.moveTo(5, 12.5);
            ctx.lineTo(10, 17.5);
            ctx.lineTo(19, 6.5);
        } else {
            ctx.moveTo(11, 9);
            ctx.lineTo(18, 9);
            ctx.arcTo(20, 9, 20, 11, 2);
            ctx.lineTo(20, 18);
            ctx.arcTo(20, 20, 18, 20, 2);
            ctx.lineTo(11, 20);
            ctx.arcTo(9, 20, 9, 18, 2);
            ctx.lineTo(9, 11);
            ctx.arcTo(9, 9, 11, 9, 2);
            ctx.moveTo(5, 15);
            ctx.lineTo(5, 5);
            ctx.quadraticCurveTo(5, 3, 7, 3);
            ctx.lineTo(17, 3);
        }
        ctx.stroke();
        ctx.restore();
    }

    function paint(ctx, w, h) {
        ctx.reset();
        if (w <= 0 || h <= 0)
            return;
        const s = uiScale;
        const extra = extraWidth;
        const bodyW = drawnBodyWidth;
        const bodyH = drawnBodyHeight;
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

        const solid = hovered || pressed || (copyShown && copyOpacity > 0.05);
        ctx.fillStyle = PillLook.rgba("#0C0E0D", solid ? 1.0 : 0.72);
        capsulePath(ctx, 0, 0, bodyW, bodyH);
        ctx.fill();

        ctx.save();
        capsulePath(ctx, 0, 0, bodyW, bodyH);
        ctx.clip();

        const baseX = -extra / 2;
        const breath = 0.5 + 0.5 * Math.sin(Date.now() / 1000 * 2.41660973353061);
        const faceAmount = faceShown ? pop : 0;
        const eyeOpacity = (0.7 + 0.3 * breath) * (1 - faceAmount);
        if (eyeOpacity > 0.001) {
            const eyeScale = (0.9 + 0.2 * breath) * (1 - 0.18 * copyFocus);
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

        if (warming)
            drawWarmup(ctx, s, bodyH, baseX, pop);
        else if (speaking)
            drawHairline(ctx, s, bodyH, baseX, pop, true);
        else if (talking) {
            if (live)
                drawHairline(ctx, s, bodyH, baseX, pop, false);
            else
                drawQuiet(ctx, s, bodyH, baseX, pop);
        }

        if (!copyShown && (sign === "mic" || sign === "offline")) {
            const size = (sign === "offline" ? 10 : 9.5) * s * 1.25;
            drawSign(ctx, sign, bodyW / 2 - signWidth / 2 - 3, 0, size, signOpacity);
        }
        if (copyShown && copyOpacity > 0.01) {
            const glow = PillLook.idleInk(light);
            const drawnW = Math.max(extra, copyWidth);
            const segLeft = bodyW / 2 - drawnW;
            const divH = Math.max(6, bodyH * 0.55);
            ctx.fillStyle = PillLook.rgba(glow, 0.35 * copyOpacity);
            ctx.fillRect(segLeft, -divH / 2, 0.75, divH);
            const iconSize = (9.5 + (13 - 9.5) * copyFocus) * s;
            const iconCx = segLeft + 0.75 + (drawnW - 0.75) / 2;
            drawCopyIcon(ctx, iconCx, 0, iconSize, copied ? PillLook.copiedInk() : glow,
                         copyOpacity, copied);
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
    onSpeakingChanged: {
        resetWave();
        canvas.requestPaint();
    }
    onWarmingChanged: canvas.requestPaint()
    onLiveChanged: {
        freezeAt = live ? 0 : Date.now();
        canvas.requestPaint();
    }
    onMicLevelChanged: canvas.requestPaint()
    onUiScaleChanged: {
        if (reduceMotion)
            stepMotion(1000);
        else
            canvas.requestPaint();
    }
    onAccentChanged: canvas.requestPaint()
    onWaveSpeedChanged: canvas.requestPaint()
    onHoveredChanged: stepMotion(reduceMotion ? 1000 : 0)
    onPressedChanged: canvas.requestPaint()
    onSignChanged: stepMotion(reduceMotion ? 1000 : 0)
    onCopyShownChanged: stepMotion(reduceMotion ? 1000 : 0)
    onCopiedChanged: canvas.requestPaint()
    onLightChanged: canvas.requestPaint()
    onPopChanged: canvas.requestPaint()
    onEyeOpenChanged: canvas.requestPaint()
    onReduceMotionChanged: stepMotion(reduceMotion ? 1000 : 0)
    onExtraWidthChanged: canvas.requestPaint()
    onCopyFocusChanged: canvas.requestPaint()
    onWaveHistoryChanged: canvas.requestPaint()
    onWaveSlotChanged: canvas.requestPaint()
    onWavePhaseChanged: canvas.requestPaint()
    onLastVoiceHeightChanged: canvas.requestPaint()

    Component.onCompleted: resetWave()

    Timer {
        id: pulse
        objectName: "pillPulse"
        interval: 33
        repeat: true
        running: root.visible && root.opacity > 0 && !root.pauseMotion
        onTriggered: {
            root.advanceWave(Date.now());
            root.stepMotion(interval);
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: root.paint(getContext("2d"), width, height)
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }

    MouseArea {
        objectName: "copySegment"
        enabled: root.copyShown && root.copyOpacity > 0.01
        x: root.width / 2 + root.drawnBodyWidth / 2 - Math.max(root.extraWidth, root.copyWidth)
        y: root.height / 2 - root.drawnBodyHeight / 2
        width: Math.max(root.extraWidth, root.copyWidth)
        height: Math.max(1, root.drawnBodyHeight)
        onClicked: root.copyRequested()
    }
}
