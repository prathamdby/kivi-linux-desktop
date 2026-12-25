pragma Singleton
import QtQuick

// Named corner radii. A pill or a circle uses height / 2, not one of these.
QtObject {
    readonly property int panel: 18
    readonly property int dialog: 16
    readonly property int frame: 14
    readonly property int row: 10
    readonly property int control: 8
    readonly property int small: 6
    readonly property int key: 4
}
