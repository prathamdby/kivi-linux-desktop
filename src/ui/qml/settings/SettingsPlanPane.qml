import QtQuick
import QtQuick.Layouts

// Frame for the plan and usage card, which is mounted in `controls`.
SettingsPane {
    title: "Plan & billing"
    property alias controls: controlsColumn.data

    ColumnLayout {
        id: controlsColumn
        objectName: "planControls"
        Layout.fillWidth: true
        spacing: 0
    }
}
