import QtQuick
import QtQuick.Controls.Material

// The outline Qt's Material text container draws, with the corner radius given by the caller.
Canvas {
    id: field

    required property Item control
    required property real radius

    readonly property string label: control.placeholderText || ""
    readonly property int lineWidth: control.activeFocus ? 2 : 1
    readonly property color lineColor: control.activeFocus ? control.Material.accentColor
        : enabled && control.hovered ? control.Material.primaryTextColor : control.Material.hintTextColor
    property real opening: label !== "" && (control.length > 0 || control.activeFocus) ? 1 : 0
    readonly property real labelWidth: Math.min(control.width - control.leftPadding - control.rightPadding,
                                                measure.implicitWidth) * (1 - 0.2 * opening)
    readonly property real labelCenter: {
        const padding = control.Material.textFieldHorizontalPadding;
        if (control.effectiveHorizontalAlignment === Text.AlignHCenter)
            return width / 2;
        if (control.effectiveHorizontalAlignment === Text.AlignRight)
            return width - labelWidth / 2 - padding;
        return padding + labelWidth / 2;
    }
    readonly property var drawn: [lineColor, lineWidth, radius, opening, labelWidth, labelCenter]

    implicitWidth: 120
    implicitHeight: control.Material.textFieldHeight
    onDrawnChanged: requestPaint()

    Behavior on opening {
        enabled: !(field.control.length > 0)
        NumberAnimation {
            duration: 300
        }
    }

    Text {
        id: measure
        visible: false
        text: field.label
        font: field.control.font
        renderType: field.control.renderType ?? Text.QtRendering
    }

    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        const pen = lineWidth;
        const w = width - pen;
        const h = height - pen;
        if (w <= 0 || h <= 0)
            return;
        const r = Math.max(0, Math.min(radius - pen / 2, w / 2, h / 2));
        const gap = opening * labelWidth / 2 + 4;
        const from = opening > 0 ? Math.max(0, labelCenter - gap - pen) : r;
        const to = opening > 0 ? labelCenter + gap : r;
        const topLeft = x => Math.PI + Math.acos((r - x) / r);

        ctx.translate(pen / 2, pen / 2);
        ctx.lineWidth = pen;
        ctx.strokeStyle = lineColor;
        ctx.lineCap = "square";
        ctx.lineJoin = "bevel";
        ctx.beginPath();
        if (from < r) {
            ctx.moveTo(r + r * Math.cos(topLeft(from)), r + r * Math.sin(topLeft(from)));
            ctx.arc(r, r, r, topLeft(from), Math.PI, true);
        } else {
            ctx.moveTo(from, 0);
            ctx.arc(r, r, r, 1.5 * Math.PI, Math.PI, true);
        }
        ctx.lineTo(0, h - r);
        ctx.arc(r, h - r, r, Math.PI, 0.5 * Math.PI, true);
        ctx.lineTo(w - r, h);
        ctx.arc(w - r, h - r, r, 0.5 * Math.PI, 0, true);
        ctx.lineTo(w, r);
        if (to > w - r) {
            ctx.arc(w - r, r, r, 2 * Math.PI, 2 * Math.PI - Math.acos(Math.min(1, (to - w + r) / r)), true);
        } else {
            ctx.arc(w - r, r, r, 2 * Math.PI, 1.5 * Math.PI, true);
            if (to < r) {
                ctx.lineTo(r, 0);
                ctx.arc(r, r, r, 1.5 * Math.PI, topLeft(to), true);
            } else {
                ctx.lineTo(to, 0);
            }
        }
        ctx.stroke();
    }
}
