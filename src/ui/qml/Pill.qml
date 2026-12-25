import QtQuick

Item {
    id: pill

    readonly property real uiScale: Math.max(0.8, Math.min(1.6, settingsModel.pillScale || 1.3))
    readonly property bool talking: recordModel.phase === "connecting"
                                    || recordModel.phase === "listening"
                                    || recordModel.phase === "finishing"
    readonly property bool listening: recordModel.phase === "listening"
    readonly property bool waveLive: recordModel.phase === "connecting" || recordModel.phase === "listening"
    readonly property bool shouldShow: serviceLink.connected && accountModel.signedIn
                                        && settingsModel.pillVisibility !== "hide"
                                        && (settingsModel.pillVisibility === "show" || talking)
    opacity: shouldShow ? 1 : 0
    Behavior on opacity {
        enabled: !pill.shouldShow
        NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
    }
    readonly property real restW: 39 * uiScale
    readonly property real restH: 15 * uiScale
    readonly property real takeW: 57 * uiScale
    readonly property real takeH: 18 * uiScale
    readonly property real slotMs: 150

    property var waveHistory: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property real waveSlot: -1
    property real waveSum: 0
    property real waveCount: 0
    property real wavePeak: 0
    property real wavePhase: 0

    function voiceHeight(raw) {
        const clamped = Math.max(0, Math.min(1, (raw - 0.175) / 0.35));
        return Math.sqrt(clamped);
    }

    function resetWave() {
        waveHistory = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
        waveSlot = -1;
        waveSum = 0;
        waveCount = 0;
        wavePeak = 0;
        wavePhase = 0;
        waveCanvas.requestPaint();
    }

    function tickWave() {
        const now = Date.now();
        const slot = Math.floor(now / slotMs);
        if (slot !== waveSlot) {
            const next = waveHistory.slice(1);
            next.push(0);
            waveHistory = next;
            waveSlot = slot;
            waveSum = 0;
            waveCount = 0;
            wavePeak = 0;
        }
        const height = voiceHeight(recordModel.micLevel || 0);
        waveSum += height;
        waveCount += 1;
        wavePeak = Math.max(wavePeak, height);
        const next = waveHistory.slice();
        next[next.length - 1] = (wavePeak + waveSum / waveCount) / 2;
        waveHistory = next;
        wavePhase = (now - slot * slotMs) / slotMs;
        waveCanvas.requestPaint();
    }

    onTalkingChanged: {
        resetWave();
        if (waveLive)
            waveTimer.restart();
        waveCanvas.requestPaint();
    }
    onWaveLiveChanged: {
        if (waveLive)
            waveTimer.restart();
        else
            waveTimer.stop();
        waveCanvas.requestPaint();
    }
    onUiScaleChanged: waveCanvas.requestPaint()

    Component.onCompleted: {
        resetWave();
        if (waveLive)
            waveTimer.start();
    }

    Timer {
        id: waveTimer
        interval: 33
        repeat: true
        running: pill.waveLive
        onTriggered: pill.tickWave()
    }

    // Soft shadow behind the pill.
    Rectangle {
        anchors.fill: body
        anchors.margins: -2
        radius: height / 2
        color: "#40000000"
        z: 0
    }

    Rectangle {
        id: body
        objectName: "capsule"
        anchors.centerIn: parent
        width: pill.talking ? pill.takeW : pill.restW
        height: pill.talking ? pill.takeH : pill.restH
        radius: height / 2
        color: "#0C0E0D"
        border.width: 1
        border.color: "#2B2E28"
        z: 1

        Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

        Canvas {
            id: waveCanvas
            anchors.fill: parent
            visible: pill.talking
            clip: true

            function capsule(ctx, x, y, w, h, r) {
                const radius = Math.min(r, w / 2, h / 2);
                ctx.beginPath();
                ctx.moveTo(x + radius, y);
                ctx.lineTo(x + w - radius, y);
                ctx.quadraticCurveTo(x + w, y, x + w, y + radius);
                ctx.lineTo(x + w, y + h - radius);
                ctx.quadraticCurveTo(x + w, y + h, x + w - radius, y + h);
                ctx.lineTo(x + radius, y + h);
                ctx.quadraticCurveTo(x, y + h, x, y + h - radius);
                ctx.lineTo(x, y + radius);
                ctx.quadraticCurveTo(x, y, x + radius, y);
                ctx.closePath();
                ctx.fill();
            }

            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                if (!pill.talking)
                    return;
                const ps = pill.uiScale;
                const cx = width / 2;
                const count = 15;
                const phase = pill.wavePhase;
                for (let i = 0; i < count; ++i) {
                    const sample = Math.max(0, Math.min(1, pill.waveHistory[count - 1 - i] || 0));
                    const offset = 21.5 - (phase + i) * 3.6;
                    if (offset < -23 || offset > 23)
                        continue;
                    const thickness = (1.3 + 0.4 * (1 - Math.min(1, sample * 6))) * ps;
                    const maxHeight = height - 7 * ps;
                    const barHeight = thickness + Math.max(0, maxHeight - thickness) * sample;
                    const edge = Math.abs(offset) > 16
                                 ? Math.max(0.35, 1 - (Math.abs(offset) - 16) / 6 * 0.65)
                                 : 1;
                    ctx.fillStyle = "rgba(255, 245, 221, " + edge.toFixed(3) + ")";
                    capsule(ctx, cx + offset * ps - thickness / 2, (height - barHeight) / 2,
                            thickness, barHeight, thickness / 2);
                }
            }
        }

        Row {
            anchors.centerIn: parent
            spacing: 9.3 * pill.uiScale
            visible: !pill.talking

            Rectangle {
                width: 1.8 * pill.uiScale
                height: 5.4 * pill.uiScale
                radius: width / 2
                color: "#F6F3EA"
            }
            Rectangle {
                width: 1.8 * pill.uiScale
                height: 5.4 * pill.uiScale
                radius: width / 2
                color: "#F6F3EA"
            }
        }
    }
}
