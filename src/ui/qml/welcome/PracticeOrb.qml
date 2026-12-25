import QtQuick

// A picture of the recording pill as it sits at the bottom of the screen.
Rectangle {
    id: orb

    property bool listening: false
    property bool processing: false
    readonly property bool active: listening || processing

    width: active ? 120 : 56
    height: active ? 32 : 14
    radius: height / 2
    color: theme.colors.sideBackground
    border.width: 1
    border.color: theme.colors.border2
    Accessible.role: Accessible.Graphic
    Accessible.name: "Kivi"

    Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Behavior on height { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

    Row {
        anchors.centerIn: parent
        spacing: 4
        visible: orb.active

        Repeater {
            model: [8, 14, 18, 12, 9]

            Rectangle {
                required property int modelData
                anchors.verticalCenter: parent.verticalCenter
                width: 4
                height: modelData
                radius: 2
                color: orb.listening ? theme.colors.stateListening : theme.colors.stateProcessing
            }
        }
    }
}
