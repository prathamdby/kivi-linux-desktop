import QtQuick

SettingsPane {
    id: pane
    title: "Permissions"

    property string access: "checking" // see SettingsMicrophoneStatus
    property bool canOpenSettings: true
    property bool openFailed: false
    property bool screenContext: false
    signal openSettingsRequested()
    signal statusRefreshRequested()
    signal screenContextToggled(bool on)

    SettingsSection {
        SettingsRow {
            objectName: "Settings.Control.microphone"
            label: "Microphone"
            caption: "Kivi listens only when you activate it. Audio is sent to Kivi for transcription."

            SettingsMicrophoneStatus {
                objectName: "microphoneStatus"
                access: pane.access
                canOpenSettings: pane.canOpenSettings
                openFailed: pane.openFailed
                onOpenSettingsRequested: pane.openSettingsRequested()
                onRefreshRequested: pane.statusRefreshRequested()
            }
        }
        SettingsRow {
            objectName: "Settings.Control.read_nearby_text"
            label: "Read nearby text"
            caption: "Helps Kivi spell names and terms right. Turning this off stops nearby-text capture."

            SettingsSwitch {
                objectName: "screenContextSwitch"
                Accessible.name: "Read nearby text"
                on: pane.screenContext
                onRequested: value => pane.screenContextToggled(value)
            }
        }
    }
}
