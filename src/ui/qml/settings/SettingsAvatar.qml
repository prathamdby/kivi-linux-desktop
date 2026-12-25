import QtQuick

// The account's initial inside a ring that fills with this month's usage.
Item {
    id: avatar

    property string name: ""
    property string email: ""
    property bool signedIn: false
    property real diameter: 34
    // Negative means no monthly limit to show.
    property real usageFraction: -1
    readonly property string displayName: !signedIn ? "Sign in" : name.trim() || email.trim() || "account"
    readonly property string initial: signedIn ? Array.from(displayName)[0].toUpperCase() : "–"

    implicitWidth: diameter
    implicitHeight: diameter

    Canvas {
        id: ring
        anchors.fill: parent
        property real fraction: Math.min(1, avatar.usageFraction)
        property color track: theme.colors.border1
        property color used: fraction >= 0.9 ? theme.colors.danger : theme.colors.accentText
        onFractionChanged: requestPaint()
        onTrackChanged: requestPaint()
        onUsedChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            const centre = width / 2;
            const radius = centre - 1.5;
            ctx.lineWidth = 2.5;
            ctx.lineCap = "round";
            ctx.strokeStyle = track;
            ctx.beginPath();
            ctx.arc(centre, centre, radius, 0, 2 * Math.PI);
            ctx.stroke();
            if (fraction <= 0)
                return;
            ctx.strokeStyle = used;
            ctx.beginPath();
            ctx.arc(centre, centre, radius, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * fraction);
            ctx.stroke();
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: avatar.diameter - 8
        height: width
        radius: width / 2
        color: theme.colors.selection

        Text {
            objectName: "avatarInitial"
            anchors.centerIn: parent
            text: avatar.initial
            color: theme.foreground
            font.pixelSize: avatar.diameter >= 52 ? 19 : 13
            font.weight: Font.DemiBold
        }
    }
}
