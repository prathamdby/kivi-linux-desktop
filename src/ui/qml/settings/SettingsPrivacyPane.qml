import QtQuick
import QtQuick.Layouts

// Frame for the privacy controls, which are mounted in `controls`.
SettingsPane {
    title: "Privacy & data"
    property alias controls: controlsColumn.data

    ColumnLayout {
        id: controlsColumn
        objectName: "privacyControls"
        Layout.fillWidth: true
        spacing: 0
    }
}
