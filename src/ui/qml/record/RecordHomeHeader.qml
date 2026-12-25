import QtQuick
import QtQuick.Controls
import "."
import ".."

Item {
    id: root
    objectName: "recordHomeHeader"
    implicitWidth: 640
    implicitHeight: 40

    property bool offline: false

    Label {
        id: title
        objectName: "recordHomeTitle"
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        text: "Home"
        color: theme.foreground
        font.family: theme.displayFont
        font.pixelSize: 32
        Accessible.role: Accessible.StaticText
        Accessible.name: "Home"
    }

    RecordOfflineMark {
        id: offlineMark
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        visible: root.offline
    }
}
