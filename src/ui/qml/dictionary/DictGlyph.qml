import QtQuick
import QtQuick.Shapes

Item {
    id: mark
    property real size: 17
    property color ink: "#84887D"
    property string pathData: ""
    property bool dots: false
    property real stroke: 1.8
    property real dotRadius: 1.6

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size
    clip: true

    Item {
        width: 24
        height: 24
        scale: mark.size / 24
        transformOrigin: Item.TopLeft
        visible: mark.dots
        enabled: false

        Repeater {
            model: [6, 12, 18]
            delegate: Rectangle {
                width: mark.dotRadius * 2
                height: mark.dotRadius * 2
                radius: mark.dotRadius
                x: modelData - mark.dotRadius
                y: 12 - mark.dotRadius
                color: mark.ink
            }
        }
    }

    Shape {
        width: 24
        height: 24
        scale: mark.size / 24
        transformOrigin: Item.TopLeft
        visible: !mark.dots && mark.pathData.length > 0
        enabled: false
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: mark.ink
            strokeWidth: mark.stroke
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: mark.pathData
            }
        }
    }
}
