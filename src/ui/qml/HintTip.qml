import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A tooltip with its own corner: the style draws 2 and gives no way to set it.
ToolTip {
    id: tip
    objectName: "hintTip"

    required property real cornerRadius

    background: Rectangle {
        implicitHeight: tip.Material.tooltipHeight
        color: tip.Material.tooltipColor
        opacity: 0.9
        radius: tip.cornerRadius
    }
}
