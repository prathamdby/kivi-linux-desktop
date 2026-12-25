import QtQuick
import QtQuick.Layouts

// Frame for the orb pane. The pill controls are built elsewhere and mounted in
// `controls`; rows that only exist on Linux go in `linuxRows`.
SettingsPane {
    title: "The orb"
    property alias controls: controlsColumn.data
    property alias linuxRows: linuxColumn.data

    ColumnLayout {
        id: controlsColumn
        objectName: "orbControls"
        Layout.fillWidth: true
        spacing: 0
    }
    ColumnLayout {
        id: linuxColumn
        objectName: "orbLinuxRows"
        Layout.fillWidth: true
        spacing: 0
    }
}
