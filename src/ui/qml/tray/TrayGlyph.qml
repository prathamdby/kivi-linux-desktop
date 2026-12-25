import QtQuick

// The popover's small line drawings.
Canvas {
    id: glyph

    // "search", "clear", "gear", "app" or "cross"
    property string kind: ""
    property color ink: theme.colors.inkTertiary

    implicitWidth: 14
    implicitHeight: 14
    onInkChanged: requestPaint()
    onKindChanged: requestPaint()

    function line(context, x1, y1, x2, y2) {
        context.moveTo(x1, y1)
        context.lineTo(x2, y2)
    }

    onPaint: {
        const context = getContext("2d")
        context.reset()
        // Everything is drawn on a 16 by 16 grid.
        context.scale(width / 16, height / 16)
        context.strokeStyle = ink
        context.lineCap = "round"
        context.lineJoin = "round"
        context.lineWidth = 1.4
        context.beginPath()
        if (kind === "search") {
            context.arc(7, 7, 5, 0, 2 * Math.PI)
            line(context, 10.8, 10.8, 14.5, 14.5)
        } else if (kind === "clear") {
            context.arc(8, 8, 6.8, 0, 2 * Math.PI)
            line(context, 5.5, 5.5, 10.5, 10.5)
            line(context, 5.5, 10.5, 10.5, 5.5)
        } else if (kind === "cross") {
            context.lineWidth = 2.6
            line(context, 2, 2, 14, 14)
            line(context, 2, 14, 14, 2)
        } else if (kind === "app") {
            context.roundedRect(1.5, 2, 13, 12, 1.5, 1.5)
            line(context, 1.5, 5.5, 14.5, 5.5)
        } else if (kind === "gear") {
            const teeth = 8
            for (let i = 0; i < teeth * 4; ++i) {
                const angle = (i - 0.5) * Math.PI / (teeth * 2)
                const radius = i % 4 < 2 ? 7 : 5.2
                const x = 8 + radius * Math.cos(angle)
                const y = 8 + radius * Math.sin(angle)
                if (i === 0)
                    context.moveTo(x, y)
                else
                    context.lineTo(x, y)
            }
            context.closePath()
            context.moveTo(10.2, 8)
            context.arc(8, 8, 2.2, 0, 2 * Math.PI)
        }
        context.stroke()
    }
}
