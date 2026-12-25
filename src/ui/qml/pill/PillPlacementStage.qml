import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Corners.js" as Corners

Item {
    id: root

    property real pillScale: 1.3
    property string accent: "paper"
    property real waveSpeed: 24
    property string position: "bottom"
    property bool hidden: false
    property bool reduceMotion: false
    property bool light: theme.light

    signal positionChangeRequested(string value)

    readonly property real topRestY: 58
    readonly property real bottomRestY: Math.max(topRestY, height - 90)
    property string shownPosition: position
    property bool dragging: false
    property bool moved: false
    property real pointerStart: 0
    property real grabOffset: 0
    property real orbY: restY(shownPosition)

    implicitHeight: width > 1 ? width * 483 / 1040 : 220
    Layout.preferredHeight: implicitHeight
    Layout.minimumHeight: implicitHeight
    clip: true
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Orb position")
    Accessible.description: qsTr("Move to top: Up arrow. Move to bottom: Down arrow.")

    function restY(pos) {
        return pos === "top" ? topRestY : bottomRestY;
    }

    function beginDrag(pointerY) {
        settle.stop();
        dragging = true;
        moved = false;
        pointerStart = pointerY;
        grabOffset = pointerY - orbY;
    }

    function dragTo(pointerY) {
        if (!dragging)
            return;
        if (!moved && Math.abs(pointerY - pointerStart) < 2.0)
            return;
        moved = true;
        orbY = Math.max(topRestY, Math.min(bottomRestY, pointerY - grabOffset));
        guides.requestPaint();
    }

    function endDrag(pointerY) {
        if (!dragging)
            return;
        dragTo(pointerY);
        dragging = false;
        if (moved)
            moveTo(orbY < height / 2.0 ? "top" : "bottom");
        else
            setOrbY(restY(shownPosition), true);
        moved = false;
        guides.requestPaint();
    }

    function cancelDrag(settlePosition) {
        dragging = false;
        moved = false;
        if (settlePosition !== false)
            setOrbY(restY(shownPosition), true);
        guides.requestPaint();
    }

    function moveTo(next) {
        const target = next === "top" ? "top" : "bottom";
        shownPosition = target;
        if (root.position !== target)
            root.positionChangeRequested(target);
        setOrbY(restY(target), true);
    }

    function setOrbY(target, animate) {
        settle.stop();
        if (!animate || reduceMotion || Math.abs(orbY - target) < 0.1) {
            orbY = target;
            return;
        }
        settle.from = orbY;
        settle.to = target;
        settle.start();
    }

    function arrange() {
        if (!dragging) {
            settle.stop();
            orbY = restY(shownPosition);
        } else {
            orbY = Math.max(topRestY, Math.min(bottomRestY, orbY));
        }
        guides.requestPaint();
    }

    onPositionChanged: {
        if (!dragging && root.position !== shownPosition) {
            shownPosition = root.position === "top" ? "top" : "bottom";
            setOrbY(restY(shownPosition), true);
            guides.requestPaint();
        }
    }
    onWidthChanged: arrange()
    onHeightChanged: arrange()
    onMovedChanged: guides.requestPaint()

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape && dragging) {
            cancelDrag();
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            cancelDrag(false);
            moveTo("top");
            event.accepted = true;
        } else if (event.key === Qt.Key_Down) {
            cancelDrag(false);
            moveTo("bottom");
            event.accepted = true;
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Space) {
            event.accepted = true;
        }
    }

    NumberAnimation {
        id: settle
        target: root
        property: "orbY"
        duration: 180
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.0, 0.0, 0.58, 1.0]
    }

    Rectangle {
        objectName: "stagePlate"
        anchors.fill: parent
        radius: Corners.dialog
        gradient: Gradient {
            GradientStop { position: 0.0; color: theme.colors.background }
            GradientStop { position: 0.56; color: theme.colors.surface1 || theme.background }
            GradientStop { position: 1.0; color: theme.colors.surface2 || theme.colors.surface1 || theme.background }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.max(18, root.height * 0.075)
        bottomLeftRadius: Corners.dialog
        bottomRightRadius: Corners.dialog
        color: theme.colors.sideBackground || theme.background
        opacity: 0.85
    }

    Canvas {
        id: guides
        anchors.fill: parent
        visible: root.moved
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            if (!root.moved)
                return;
            const stroke = String(theme.colors.inkSecondary || theme.colors.muted || theme.foreground);
            ctx.strokeStyle = stroke;
            ctx.lineWidth = 1;
            ctx.setLineDash([3, 3]);
            for (const y of [root.topRestY, root.bottomRestY]) {
                ctx.beginPath();
                ctx.arc(width / 2, y, 21, 0, Math.PI * 2);
                ctx.stroke();
            }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }

    Item {
        id: orbButton
        objectName: "placementOrb"
        width: 78
        height: 78
        x: root.width / 2 - width / 2
        y: root.orbY - height / 2
        opacity: root.hidden ? 0.4 : 1.0

        PillOrb {
            anchors.fill: parent
            pillScale: root.pillScale
            accent: root.accent
            waveSpeed: root.waveSpeed
            talking: false
            hovered: orbMouse.containsMouse
            light: root.light
            reduceMotion: root.reduceMotion
        }

        MouseArea {
            id: orbMouse
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton
            onPressed: function(mouse) {
                root.forceActiveFocus();
                root.beginDrag(mouse.y + orbButton.y);
            }
            onPositionChanged: function(mouse) {
                if (pressed)
                    root.dragTo(mouse.y + orbButton.y);
            }
            onReleased: function(mouse) {
                if (root.dragging)
                    root.endDrag(mouse.y + orbButton.y);
            }
            onCanceled: root.cancelDrag()
        }
    }

    Rectangle {
        anchors.fill: orbButton
        anchors.margins: 5
        radius: width / 2
        color: "transparent"
        border.width: 1
        border.color: theme.colors.border2 || theme.colors.hairline || theme.colors.selection
        visible: root.activeFocus && !root.dragging
    }

    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 10
        anchors.bottomMargin: 10
        text: qsTr("Drag the orb")
        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
        font.pixelSize: 12
    }
}
