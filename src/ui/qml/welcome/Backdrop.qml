import QtQuick

// The soft glow in two corners behind every walkthrough page.
Rectangle {
    id: backdrop

    color: theme.background

    Canvas {
        id: glow
        anchors.fill: parent

        property color tint: theme.accent
        onTintChanged: requestPaint()

        onPaint: {
            const context = getContext("2d");
            context.reset();
            const corner = (x, y, radius, alpha) => {
                const gradient = context.createRadialGradient(x, y, 40, x, y, radius);
                gradient.addColorStop(0, Qt.rgba(tint.r, tint.g, tint.b, alpha));
                gradient.addColorStop(1, Qt.rgba(tint.r, tint.g, tint.b, 0));
                context.fillStyle = gradient;
                context.fillRect(0, 0, width, height);
            };
            corner(0, 0, 900, 0.1);
            corner(width, height, 850, 0.14);
        }
    }
}
