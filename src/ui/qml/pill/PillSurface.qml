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
    property bool handleHovered: false
    property bool pressed: false
    property string sign: ""
    property bool copyShown: false
    property bool copied: false
    property bool movable: true
    property bool reduceMotion: false
    property bool light: theme.light

    signal copyRequested()

    readonly property real uiScale: PillLook.clampScale(pillScale)
    property real handleReveal: (movable && hovered) ? 1 : 0
    property real handleLit: (movable && handleHovered) ? 1 : 0

    implicitWidth: Math.round((57 + 16) * uiScale) + 16
    implicitHeight: Math.round(18 * uiScale) + 33

    Behavior on handleReveal {
        enabled: !root.reduceMotion
        NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
    }
    Behavior on handleLit {
        enabled: !root.reduceMotion
        NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
    }

    PillOrb {
        id: orb
        x: 0
        y: 17
        width: root.width
        height: root.height - 17
        pillScale: root.pillScale
        talking: root.talking
        speaking: root.speaking
        warming: root.warming
        live: root.live
        micLevel: root.micLevel
        accent: root.accent
        waveSpeed: root.waveSpeed
        hovered: root.hovered || root.handleHovered
        pressed: root.pressed
        sign: root.sign
        copyShown: root.copyShown
        copied: root.copied
        reduceMotion: root.reduceMotion
        light: root.light
        onCopyRequested: root.copyRequested()
    }

    Canvas {
        id: handle
        anchors.fill: parent
        visible: root.movable && root.handleReveal > 0.004
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            const reveal = Math.max(0, Math.min(1, root.handleReveal));
            const lit = Math.max(0, Math.min(1, root.handleLit));
            const strength = (0.55 * reveal + 0.45 * lit) * (0.92 + 0.08 * lit);
            if (strength <= 0.004)
                return;
            const unit = 0.8 + 0.35 * lit;
            const spacing = 7.0 * unit;
            const radius = 2.0 * unit;
            const spread = 1.0 + 2.0 * lit;
            const halo = strength * (0.4 * (1.0 - lit) + 0.7 * lit);
            const cx = width / 2;
            const cy = 10;
            for (let i = -1; i <= 1; ++i) {
                for (let j = 0; j <= 1; ++j) {
                    const x = cx + i * spacing;
                    const y = cy + (j === 0 ? -spacing / 2 : spacing / 2);
                    if (lit > 0.001) {
                        ctx.fillStyle = PillLook.rgba("#F6F3EA", halo * 0.1);
                        ctx.beginPath();
                        ctx.arc(x, y, radius + spread * 0.85 * unit, 0, Math.PI * 2);
                        ctx.fill();
                        ctx.fillStyle = PillLook.rgba("#F6F3EA", halo * 0.3);
                        ctx.beginPath();
                        ctx.arc(x, y, radius + spread * 0.35 * unit, 0, Math.PI * 2);
                        ctx.fill();
                    }
                    ctx.fillStyle = PillLook.mixRgba("#878787", "#F6F3EA", lit, strength);
                    ctx.beginPath();
                    ctx.arc(x, y, radius, 0, Math.PI * 2);
                    ctx.fill();
                }
            }
        }
    }

    onHandleRevealChanged: handle.requestPaint()
    onHandleLitChanged: handle.requestPaint()
    onUiScaleChanged: handle.requestPaint()
}
