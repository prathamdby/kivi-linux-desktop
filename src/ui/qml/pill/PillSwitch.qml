import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "Corners.js" as Corners

Switch {
    id: control

    implicitHeight: 24
    Material.roundedScale: Corners.switchTrack

    indicator: Rectangle {
        width: 30
        height: 18
        radius: Corners.switchTrack
        y: (control.height - height) / 2
        color: !control.enabled
               ? (control.checked ? control.Material.switchDisabledCheckedTrackColor
                                  : control.Material.switchDisabledUncheckedTrackColor)
               : (control.checked ? control.Material.switchCheckedTrackColor
                                  : control.Material.switchUncheckedTrackColor)
        border.width: control.checked ? 0 : 2
        border.color: control.Material.switchUncheckedHandleColor

        Rectangle {
            width: 14
            height: 14
            radius: width / 2
            y: (parent.height - height) / 2
            x: control.checked ? parent.width - width - 2 : 2
            color: !control.enabled
                   ? (control.checked ? control.Material.switchDisabledCheckedHandleColor
                                      : control.Material.switchDisabledUncheckedHandleColor)
                   : (control.checked ? control.Material.switchCheckedHandleColor
                                      : control.Material.switchUncheckedHandleColor)
        }
    }
}
