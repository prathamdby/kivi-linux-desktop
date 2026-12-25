import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

SettingsPane {
    id: pane
    title: "Microphone"

    property string access: "checking" // see SettingsMicrophoneStatus
    property bool canOpenSettings: true
    property bool openFailed: false
    property string deviceState: "checking" // "checking", "ready" or "failed"
    // [{name, label, isDefault}]
    property var devices: []
    // Whether the list updates by itself as devices come and go.
    property bool observing: true
    property string inputDevice: "" // "" is the system default
    property string inputDeviceLabel: "" // last known label of the saved device
    property alias testing: test.testing
    property alias testNotice: test.notice
    property alias testNoticeFailed: test.noticeFailed
    property alias meterVisible: test.meterVisible
    property alias meterFraction: test.meterFraction

    signal openSettingsRequested()
    signal statusRefreshRequested()
    signal devicesRefreshRequested()
    signal deviceSelected(string name)
    signal testToggleRequested()
    signal testShownChanged(bool shown)

    readonly property var defaultDevice: devices.find(device => device.isDefault) || null
    readonly property string defaultLabel: defaultDevice ? defaultDevice.label : ""
    readonly property bool savedMissing: inputDevice !== "" && !devices.some(device => device.name === inputDevice)
    readonly property var choices: {
        const list = [{ name: "", label: defaultDevice ? "System default (" + defaultLabel + ")" : "System default" }];
        const sorted = devices.slice().sort((a, b) => (b.isDefault ? 1 : 0) - (a.isDefault ? 1 : 0)
                                                       || a.label.localeCompare(b.label));
        for (const device of sorted)
            list.push({ name: device.name, label: device.isDefault ? device.label + " · default" : device.label });
        if (savedMissing) {
            list.push({ name: inputDevice,
                        label: inputDeviceLabel !== "" ? inputDeviceLabel + " · unavailable"
                                                       : "Saved microphone · unavailable" });
        }
        return list;
    }
    readonly property bool hasDevices: deviceState === "ready" && devices.length > 0

    Component.onDestruction: testShownChanged(false)

    function choiceIndex() {
        return Math.max(0, choices.findIndex(choice => choice.name === inputDevice));
    }

    SettingsSection {
        title: "Input"

        SettingsRow {
            objectName: "Settings.Control.microphone_access"
            visible: pane.access !== "granted"
            label: "Microphone access"
            caption: "Kivi listens only while you dictate. Audio is sent to Kivi for transcription. Failed recordings stay in Kivi's private app folder on this PC when retry is enabled."

            SettingsMicrophoneStatus {
                objectName: "microphoneStatus"
                access: pane.access
                canOpenSettings: pane.canOpenSettings
                openFailed: pane.openFailed
                onOpenSettingsRequested: pane.openSettingsRequested()
                onRefreshRequested: pane.statusRefreshRequested()
            }
        }
        Rectangle {
            visible: pane.access !== "granted"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            implicitHeight: 1
            color: theme.colors.border1
        }

        SettingsRow {
            objectName: "checkingMicrophones"
            visible: pane.deviceState === "checking"
            label: "Checking microphones…"
        }
        SettingsRow {
            objectName: "microphonesFailed"
            visible: pane.deviceState === "failed"
            label: "Couldn't check microphones"
            caption: "Reopen this page to try again."
        }
        SettingsRow {
            objectName: "noMicrophone"
            visible: pane.deviceState === "ready" && pane.devices.length === 0
            label: "No microphone found"
            caption: pane.observing ? "Connect one and it'll appear here automatically."
                                    : "Connect one, then reopen this page."
        }
        SettingsRow {
            objectName: "inputDeviceRow"
            visible: pane.hasDevices
            label: "Input device"
            caption: pane.inputDevice === "" && pane.defaultDevice
                     ? "Now: " + pane.defaultLabel + "."
                     : "Which mic Kivi records from (or the system default)."

            ComboBox {
                objectName: "inputDeviceBox"
                implicitContentWidthPolicy: ComboBox.WidestText
                Layout.minimumWidth: 240
                Layout.maximumWidth: 420
                Accessible.name: "Input device"
                model: pane.choices
                textRole: "label"
                currentIndex: pane.choiceIndex()
                Material.roundedScale: theme.radius
                onActivated: index => {
                    const name = pane.choices[index].name;
                    currentIndex = Qt.binding(() => pane.choiceIndex());
                    pane.deviceSelected(name);
                }
            }
        }
        SettingsRow {
            objectName: "unavailableMicrophone"
            visible: pane.hasDevices && pane.savedMissing
            label: pane.inputDeviceLabel !== "" ? pane.inputDeviceLabel + " unavailable"
                                                : "Selected mic unavailable"
            caption: "It isn't connected or is turned off. New recordings use the system default"
                     + (pane.defaultDevice ? " (" + pane.defaultLabel + ")" : "") + " until it's back."

            Label {
                text: "Using default"
                color: theme.colors.stateProcessing
                font.pixelSize: 13
            }
        }
        SettingsButton {
            objectName: "refreshMicrophones"
            visible: !pane.observing
            Layout.alignment: Qt.AlignRight
            Layout.rightMargin: 10
            text: "Refresh"
            onClicked: pane.devicesRefreshRequested()
        }
        SettingsMicrophoneTest {
            id: test
            objectName: "Settings.Control.test_microphone"
            visible: pane.hasDevices
            accessAvailable: pane.access !== "missing"
            onToggleRequested: pane.testToggleRequested()
            onShownChanged: shown => { if (pane) pane.testShownChanged(shown); }
        }
    }
}
