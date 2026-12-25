import QtQuick
import QtQuick.Controls

// Two clicks to act. It disarms after a while, on focus loss, or on a click
// anywhere else.
SettingsButton {
    id: button

    property string title: ""
    property string confirmation: ""
    property string busyText: ""
    property bool busy: false
    property bool alwaysDestructive: false
    property bool armed: false
    property int timeoutMs: 5000
    signal confirmed()

    text: busy ? busyText : armed ? confirmation : title
    destructive: alwaysDestructive || armed
    Accessible.name: text
    ToolTip.visible: armed && hovered
    ToolTip.text: "Click again to confirm"

    onClicked: {
        if (armed) {
            armed = false;
            confirmed();
        } else {
            forceActiveFocus();
            armed = true;
        }
    }
    onActiveFocusChanged: if (!activeFocus) armed = false
    onVisibleChanged: if (!visible) armed = false

    Timer {
        running: button.armed
        interval: button.timeoutMs
        onTriggered: button.armed = false
    }

    MouseArea {
        parent: button.armed && button.Window.window ? button.Window.window.contentItem : button
        visible: button.armed
        anchors.fill: parent
        z: 1000
        onPressed: mouse => {
            if (!button.contains(mapToItem(button, mouse.x, mouse.y)))
                button.armed = false;
            mouse.accepted = false;
        }
    }
}
