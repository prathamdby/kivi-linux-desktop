.pragma library

var quietShape = [0.5, 0.72, 1.0, 1.0, 1.0, 0.72, 0.5];
var barSeeds = [0.55, 0.9, 0.4, 1.0, 0.65, 0.85, 0.5];
var barPhases = [0.0, 1.7, 3.1, 4.4, 0.9, 2.4, 5.2];
var edgeDim = [0.35, 0.62, 1.0, 1.0, 1.0, 0.62, 0.35];

function clampScale(scale) {
    if (!isFinite(scale))
        return 1.3;
    return Math.max(0.8, Math.min(1.6, scale));
}

function waveSlotMs(speed) {
    return 3.6 / Math.max(8, Math.min(48, speed || 24)) * 1000;
}

function voiceHeight(raw) {
    const clamped = Math.max(0, Math.min(1, (raw - 0.175) / 0.35));
    return Math.sqrt(clamped);
}

function accentColor(name) {
    switch ((name || "").toLowerCase()) {
    case "amber": return "#F6B23E";
    case "white": return "#FAFAFA";
    case "silver": return "#D6DCE6";
    case "paper": return "#FFF5DD";
    case "pistachio": return "#BBD987";
    case "sky": return "#30BCED";
    case "lilac": return "#E0D2FF";
    case "butter": return "#FCFC62";
    case "tomato": return "#FC5130";
    default: return "#FFF5DD";
    }
}

function processingColor() {
    return "#5E92FF";
}

function warmupColor() {
    return "#ACB0A8";
}

function idleInk(light) {
    return light ? "#747E8E" : "#D6DCE6";
}

function copiedInk() {
    return "#BBD987";
}

var sweepAccents = [
    [48, 188, 237],
    [224, 210, 255],
    [252, 81, 48],
    [252, 252, 98],
    [187, 217, 135]
];

function sweepRgb(p) {
    const n = sweepAccents.length;
    const base = Math.floor(p);
    let t = p - base;
    t = t * t * (3 - 2 * t);
    const i = ((base % n) + n) % n;
    const a = sweepAccents[i];
    const b = sweepAccents[(i + 1) % n];
    return [
        Math.round(a[0] + (b[0] - a[0]) * t),
        Math.round(a[1] + (b[1] - a[1]) * t),
        Math.round(a[2] + (b[2] - a[2]) * t)
    ];
}

function easeFactor(dtMs) {
    const frames = Math.min(3, Math.max(0, dtMs / 16));
    return 1 - Math.pow(1 - 0.18, frames);
}

function easeToward(current, target, dtMs, snap, reduceMotion) {
    if (reduceMotion)
        return target;
    let next = current + (target - current) * easeFactor(dtMs);
    if (Math.abs(target - next) < snap)
        next = target;
    return next;
}

function rgba(hex, alpha) {
    const value = String(hex).replace("#", "");
    const r = parseInt(value.substring(0, 2), 16);
    const g = parseInt(value.substring(2, 4), 16);
    const b = parseInt(value.substring(4, 6), 16);
    return "rgba(" + r + ", " + g + ", " + b + ", " + alpha + ")";
}

function mixRgba(from, to, amount, alpha) {
    const a = String(from).replace("#", "");
    const b = String(to).replace("#", "");
    const t = Math.max(0, Math.min(1, amount));
    const r = Math.round(parseInt(a.substring(0, 2), 16) + (parseInt(b.substring(0, 2), 16) - parseInt(a.substring(0, 2), 16)) * t);
    const g = Math.round(parseInt(a.substring(2, 4), 16) + (parseInt(b.substring(2, 4), 16) - parseInt(a.substring(2, 4), 16)) * t);
    const bl = Math.round(parseInt(a.substring(4, 6), 16) + (parseInt(b.substring(4, 6), 16) - parseInt(a.substring(4, 6), 16)) * t);
    return "rgba(" + r + ", " + g + ", " + bl + ", " + alpha + ")";
}
