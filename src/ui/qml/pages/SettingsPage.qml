import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: settingsPage
    required property var shell
    readonly property bool typing: microphoneBox.activeFocus || idleTimeoutSpin.activeFocus
                                 || pillVisibilityBox.activeFocus || pillPositionBox.activeFocus
                                 || pillSizeSlider.activeFocus || soundsSwitch.activeFocus
                                 || voiceSendTriggerField.activeFocus

    readonly property var planUsage: backend.planUsage

    property var languageOptions: [
        { label: qsTr("Auto-detect"), value: "" },
        { label: "English", value: "en-IN" },
        { label: "हिन्दी", value: "hi-IN" },
        { label: "தமிழ்", value: "ta-IN" },
        { label: "తెలుగు", value: "te-IN" },
        { label: "বাংলা", value: "bn-IN" },
        { label: "ಕನ್ನಡ", value: "kn-IN" },
        { label: "मराठी", value: "mr-IN" },
        { label: "ગુજરાતી", value: "gu-IN" },
        { label: "മലയാളം", value: "ml-IN" },
        { label: "ਪੰਜਾਬੀ", value: "pa-IN" },
        { label: "ଓଡ଼ିଆ", value: "or-IN" }
    ]

    property var styleOptions: [
        { label: qsTr("Account default"), value: "" },
        { label: qsTr("Verbatim"), value: "verbatim" },
        { label: qsTr("Casual"), value: "casual" },
        { label: qsTr("Formal"), value: "formal" },
        { label: qsTr("Transliteration"), value: "transliteration" }
    ]

    property var appearanceOptions: [
        { label: qsTr("System"), value: "system" },
        { label: qsTr("Light"), value: "light" },
        { label: qsTr("Dark"), value: "dark" }
    ]

    property var pillVisibilityOptions: [
        { label: qsTr("Always"), value: "show" },
        { label: qsTr("While talking"), value: "auto" },
        { label: qsTr("Never"), value: "hide" }
    ]

    property var pillPositionOptions: [
        { label: qsTr("Top center"), value: "top" },
        { label: qsTr("Bottom center"), value: "bottom" }
    ]

    property var audioWhenDictatingOptions: [
        { label: qsTr("Keep playing"), value: "keepPlaying" },
        { label: qsTr("Lower"), value: "lower" },
        { label: qsTr("Mute"), value: "mute" },
        { label: qsTr("Pause"), value: "pause" },
        { label: qsTr("Muffle"), value: "muffle" }
    ]

    function audioDeviceIndex(name) {
        const devices = backend.audioDevices;
        for (let i = 0; i < devices.length; ++i) {
            if (devices[i].name === name)
                return i;
        }
        return 0;
    }

    function formatDay(iso) {
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return iso + "";
        return Qt.locale().toString(date, "MMM d, yyyy");
    }

    function orgPolicyCaption(canEdit, zdr) {
        if (backend.privacyLoading && !backend.privacyLoaded)
            return qsTr("Loading organization policy…");
        if (!backend.orgRoleKnown)
            return qsTr("Organization permissions couldn't be verified. Try opening this page again.");
        if (!backend.orgPolicyKnown)
            return qsTr("Organization policy couldn't be verified. Reopen this page before relying on this setting.");
        if (!canEdit)
            return qsTr("Set by your organization. Only an owner can change this.");
        return zdr ? qsTr("Keeps new history and learned memory on each team member's device.")
                   : qsTr("Applies to everyone in this team.");
    }

    Flickable {
        id: settingsFlick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: settingsColumn.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: settingsColumn
            readonly property int sideMargin: 32
            x: Math.max(sideMargin, (settingsFlick.width - width) / 2)
            y: sideMargin
            width: Math.min(960, Math.max(0, settingsFlick.width - 2 * sideMargin))
            spacing: 24

            Label {
                text: qsTr("Settings")
                font.pixelSize: 32
                font.family: theme.displayFont
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("General")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: generalContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    ColumnLayout {
                        id: generalContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        GridLayout {
                            id: languageRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Language")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Leave the language empty to let Kivi detect it")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                objectName: "languageBox"
                                Accessible.name: qsTr("Language")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: languageRow.columns === 1
                                model: settingsPage.languageOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.languageOptions, backend.languageHint)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setLanguageHint(settingsPage.languageOptions[currentIndex].value)
                            }
                        }

                        GridLayout {
                            id: styleRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Style")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Per-app styles from your account still apply unless you choose one here")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                objectName: "styleBox"
                                Accessible.name: qsTr("Style")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: styleRow.columns === 1
                                model: settingsPage.styleOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.styleOptions, backend.stylePreset)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setStylePreset(settingsPage.styleOptions[currentIndex].value)
                            }
                        }

                        GridLayout {
                            id: appearanceRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Appearance")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Follow the system theme or choose Kivi's light or dark appearance")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                objectName: "appearanceBox"
                                Accessible.name: qsTr("Appearance")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: appearanceRow.columns === 1
                                model: settingsPage.appearanceOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.appearanceOptions, backend.appearance)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setAppearance(settingsPage.appearanceOptions[currentIndex].value)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("Dictation")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: dictationContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    ColumnLayout {
                        id: dictationContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        GridLayout {
                            id: autoPasteRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Auto-paste")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("When off, Kivi copies the text to the clipboard")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: autoPasteRow.columns === 1
                                implicitHeight: autoPasteSwitch.implicitHeight
                                Switch {
                                    id: autoPasteSwitch
                                    objectName: "autoPasteSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Auto-paste")
                                    checked: backend.autoPaste
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setAutoPaste(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Voice send")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Say the trigger word at the end of a dictation to paste the text without the trigger. Requires auto-paste.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendRow.columns === 1
                                implicitHeight: voiceSendSwitch.implicitHeight
                                Switch {
                                    id: voiceSendSwitch
                                    objectName: "voiceSendSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Voice send")
                                    checked: backend.voiceSendEnabled
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setVoiceSendEnabled(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendTriggerRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Trigger word")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Word or short phrase that ends a dictation")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendTriggerRow.columns === 1
                                implicitHeight: voiceSendTriggerField.implicitHeight
                                TextField {
                                    id: voiceSendTriggerField
                                    objectName: "voiceSendTriggerField"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    Accessible.name: qsTr("Trigger word")
                                    text: backend.voiceSendTrigger
                                    maximumLength: 64
                                    placeholderText: qsTr("send")
                                    Material.roundedScale: theme.radius
                                    onEditingFinished: {
                                        backend.setVoiceSendTrigger(text);
                                        text = backend.voiceSendTrigger;
                                    }
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendAutoStopRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Stop on trigger")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("End recording as soon as the trigger is heard")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendAutoStopRow.columns === 1
                                implicitHeight: voiceSendAutoStopSwitch.implicitHeight
                                Switch {
                                    id: voiceSendAutoStopSwitch
                                    objectName: "voiceSendAutoStopSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Stop on trigger")
                                    checked: backend.voiceSendAutoStop
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setVoiceSendAutoStop(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendPressEnterRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Press Enter")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Press Enter in the target after the trigger is handled")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendPressEnterRow.columns === 1
                                implicitHeight: voiceSendPressEnterSwitch.implicitHeight
                                Switch {
                                    id: voiceSendPressEnterSwitch
                                    objectName: "voiceSendPressEnterSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Press Enter")
                                    checked: backend.voiceSendPressEnter
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setVoiceSendPressEnter(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendAllowTerminalsRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Enter in terminals")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Allow Enter in terminal windows. A terminal can run commands when it receives Enter.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendAllowTerminalsRow.columns === 1
                                implicitHeight: voiceSendAllowTerminalsSwitch.implicitHeight
                                Switch {
                                    id: voiceSendAllowTerminalsSwitch
                                    objectName: "voiceSendAllowTerminalsSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Enter in terminals")
                                    checked: backend.voiceSendAllowTerminals
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setVoiceSendAllowTerminals(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: voiceSendAllowUnverifiedFocusRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Allow unverified focus")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Paste and press Enter when Kivi can't verify the focused field")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: voiceSendAllowUnverifiedFocusRow.columns === 1
                                implicitHeight: voiceSendAllowUnverifiedFocusSwitch.implicitHeight
                                Switch {
                                    id: voiceSendAllowUnverifiedFocusSwitch
                                    objectName: "voiceSendAllowUnverifiedFocusSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Allow unverified focus")
                                    checked: backend.voiceSendAllowUnverifiedFocus
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setVoiceSendAllowUnverifiedFocus(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: screenContextRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Screen context")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Read nearby on-screen text to spell names and terms. Incognito blocks this.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: screenContextRow.columns === 1
                                implicitHeight: screenContextSwitch.implicitHeight
                                Switch {
                                    id: screenContextSwitch
                                    objectName: "screenContextSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Screen context")
                                    checked: backend.screenContext
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setScreenContext(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: incognitoRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Incognito")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Kivi doesn't save what you say. It still pastes each dictation. Incognito turns off when Kivi restarts.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: incognitoRow.columns === 1
                                implicitHeight: incognitoSwitch.implicitHeight
                                Switch {
                                    id: incognitoSwitch
                                    objectName: "incognitoSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Incognito")
                                    checked: backend.incognito
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setIncognito(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: idleTimeoutRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Idle timeout")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Stop listening after this much silence")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: idleTimeoutRow.columns === 1
                                implicitHeight: idleTimeoutSpin.implicitHeight
                                SpinBox {
                                    id: idleTimeoutSpin
                                    objectName: "idleTimeoutSpin"
                                    width: Math.min(parent.width, 180)
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Idle timeout in seconds")
                                    from: 30
                                    to: 1800
                                    stepSize: 30
                                    editable: true
                                    value: backend.idleTimeoutSecs
                                    textFromValue: function(value) { return value + " s"; }
                                    valueFromText: function(text) {
                                        const parsed = parseInt(text, 10);
                                        return isNaN(parsed) ? backend.idleTimeoutSecs : parsed;
                                    }
                                    Material.roundedScale: theme.radius
                                    onValueModified: backend.setIdleTimeoutSecs(value)
                                }
                            }
                        }

                        GridLayout {
                            id: microphoneRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Microphone")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Leave empty for the system default microphone")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: microphoneRow.columns === 1
                                implicitHeight: microphoneControl.implicitHeight
                                RowLayout {
                                    id: microphoneControl
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    spacing: 8
                                    ComboBox {
                                        id: microphoneBox
                                        objectName: "microphoneBox"
                                        Accessible.name: qsTr("Microphone")
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        model: backend.audioDevices
                                        textRole: "label"
                                        valueRole: "name"
                                        currentIndex: settingsPage.audioDeviceIndex(backend.inputDevice)
                                        Material.roundedScale: theme.radius
                                        onActivated: backend.setInputDevice(model[currentIndex].name)
                                    }
                                    Button {
                                        objectName: "refreshMicrophonesButton"
                                        text: qsTr("Refresh")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.refreshAudioDevices()
                                    }
                                }
                            }
                        }
                        Label {
                            objectName: "microphoneListError"
                            visible: backend.audioDevicesFailed
                            Layout.fillWidth: true
                            text: qsTr("Could not read the microphone list.")
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("Pill & sounds")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: pillContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    ColumnLayout {
                        id: pillContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        GridLayout {
                            id: pillVisibilityRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Show pill")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Show the pill all the time, only while talking, or never")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                id: pillVisibilityBox
                                objectName: "pillVisibilityBox"
                                Accessible.name: qsTr("Show pill")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: pillVisibilityRow.columns === 1
                                model: settingsPage.pillVisibilityOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.pillVisibilityOptions, backend.pillVisibility)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setPillVisibility(settingsPage.pillVisibilityOptions[currentIndex].value)
                            }
                        }

                        GridLayout {
                            id: pillPositionRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Position")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Pin the pill to the top or bottom center of the active screen")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                id: pillPositionBox
                                objectName: "pillPositionBox"
                                Accessible.name: qsTr("Position")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: pillPositionRow.columns === 1
                                model: settingsPage.pillPositionOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.pillPositionOptions, backend.pillPosition)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setPillPosition(settingsPage.pillPositionOptions[currentIndex].value)
                            }
                        }

                        GridLayout {
                            id: pillSizeRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Pill size")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("%1% of the app's pill").arg(Math.round(backend.pillScale * 100))
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Slider {
                                id: pillSizeSlider
                                objectName: "pillSizeSlider"
                                Accessible.name: qsTr("Pill size")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: pillSizeRow.columns === 1
                                from: 0.8
                                to: 1.6
                                stepSize: 0.05
                                value: backend.pillScale
                                onMoved: backend.setPillScale(value)
                            }
                        }

                        GridLayout {
                            id: soundsRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Sounds")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Tones when recording starts, stops, or finishes")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: soundsRow.columns === 1
                                implicitHeight: soundsSwitch.implicitHeight
                                Switch {
                                    id: soundsSwitch
                                    objectName: "soundsSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Sounds")
                                    checked: backend.sounds
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setSounds(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: audioWhenDictatingRow
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Audio when dictating")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("What happens to music and video while Kivi listens")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                id: audioWhenDictatingBox
                                objectName: "audioWhenDictatingBox"
                                Accessible.name: qsTr("Audio when dictating")
                                Layout.preferredWidth: 320
                                Layout.fillWidth: audioWhenDictatingRow.columns === 1
                                model: settingsPage.audioWhenDictatingOptions
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: shell.indexOfValue(settingsPage.audioWhenDictatingOptions,
                                                               backend.audioWhenDictating)
                                Material.roundedScale: theme.radius
                                onActivated: backend.setAudioWhenDictating(
                                                 settingsPage.audioWhenDictatingOptions[currentIndex].value)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                id: privacySection
                objectName: "privacySection"
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("Privacy & data")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: privacyContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    ColumnLayout {
                        id: privacyContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        GridLayout {
                            id: clipboardHistoryRow
                            objectName: "clipboardHistoryRow"
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Clipboard history")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Keep a searchable history of your dictations and copies on this computer. Incognito pauses it.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: clipboardHistoryRow.columns === 1
                                implicitHeight: clipboardHistorySwitch.implicitHeight
                                Switch {
                                    id: clipboardHistorySwitch
                                    objectName: "clipboardHistorySwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Clipboard history")
                                    checked: backend.clipboardHistory
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setClipboardHistory(checked)
                                }
                            }
                        }

                        GridLayout {
                            id: retryFailedRow
                            objectName: "retryFailedRow"
                            Layout.fillWidth: true
                            columns: width >= 560 ? 2 : 1
                            columnSpacing: 24
                            rowSpacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Retry failed dictations")
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Keep failed recordings on this PC so you can retry them")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                            Item {
                                Layout.preferredWidth: 320
                                Layout.fillWidth: retryFailedRow.columns === 1
                                implicitHeight: retainFailedTakeAudioSwitch.implicitHeight
                                Switch {
                                    id: retainFailedTakeAudioSwitch
                                    objectName: "retainFailedTakeAudioSwitch"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: qsTr("Retry failed dictations")
                                    checked: backend.retainFailedTakeAudio
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setRetainFailedTakeAudio(checked)
                                }
                            }
                        }

                        Rectangle {
                            id: privacyLocalWarningRow
                            objectName: "privacyLocalWarningRow"
                            visible: backend.privacyLocalWarning !== ""
                            Layout.fillWidth: true
                            implicitHeight: privacyLocalWarningLabel.implicitHeight + 20
                            color: "transparent"
                            border.color: shell.danger
                            radius: Math.min(8, theme.radius)

                            Label {
                                id: privacyLocalWarningLabel
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.margins: 10
                                text: backend.privacyLocalWarning
                                color: shell.danger
                                wrapMode: Text.Wrap
                                font.pixelSize: 13
                            }
                        }

                        Label {
                            visible: !backend.signedIn
                            Layout.fillWidth: true
                            text: qsTr("Sign in to manage privacy and data.")
                            color: shell.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }

                        ColumnLayout {
                            visible: backend.signedIn
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                id: privacyErrorRow
                                visible: backend.privacyError !== ""
                                Layout.fillWidth: true
                                implicitHeight: privacyErrorContent.implicitHeight + 20
                                color: "transparent"
                                border.color: shell.danger
                                radius: Math.min(8, theme.radius)

                                RowLayout {
                                    id: privacyErrorContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 10
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.privacyError
                                        color: shell.danger
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 13
                                    }
                                    Button {
                                        text: qsTr("Retry")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.refreshPrivacy()
                                    }
                                }
                            }

                            Label {
                                visible: backend.privacyLoading && !backend.privacyLoaded
                                Layout.fillWidth: true
                                text: qsTr("Loading privacy settings…")
                                color: shell.muted
                                font.pixelSize: 13
                            }

                            Rectangle {
                                id: privacyZdrBanner
                                objectName: "privacyZdrBanner"
                                visible: backend.privacyLoaded && backend.zdrActive
                                Layout.fillWidth: true
                                implicitHeight: zdrBannerLabel.implicitHeight + 24
                                color: theme.colors.accentWash || theme.colors.surface2 || theme.background
                                border.color: theme.accent
                                radius: Math.min(10, theme.radius)

                                Label {
                                    id: zdrBannerLabel
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.margins: 12
                                    text: qsTr("Zero data retention is on. New history and memory stay on this device. Audio is still sent for transcription.")
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 13
                                }
                            }

                            GridLayout {
                                id: deviceOnlyRow
                                Layout.fillWidth: true
                                columns: width >= 560 ? 2 : 1
                                columnSpacing: 24
                                rowSpacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Keep my memory on this device only")
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.privacyLoaded
                                              ? qsTr("New history and learned memory stay on this PC. Audio still goes to Kivi for transcription. When retention is on, Kivi briefly reads the field where you dictated, including existing text, to learn your corrections. This differs from Read nearby text.")
                                              : backend.privacyError !== ""
                                                ? qsTr("Server retention couldn't be verified. Reopen this page before relying on this setting.")
                                                : qsTr("Loading privacy settings…")
                                        color: shell.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Item {
                                    Layout.preferredWidth: 320
                                    Layout.fillWidth: deviceOnlyRow.columns === 1
                                    implicitHeight: deviceOnlySwitch.implicitHeight
                                    Switch {
                                        id: deviceOnlySwitch
                                        objectName: "deviceOnlySwitch"
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        Accessible.name: qsTr("Keep my memory on this device only")
                                        checked: !backend.dataRetentionEnabled || backend.orgEnforceZdr
                                        enabled: backend.privacyLoaded && !backend.privacyLoading && !backend.orgEnforceZdr
                                        Material.roundedScale: theme.radius
                                        onToggled: backend.setDataRetention(!checked)
                                    }
                                }
                            }

                            GridLayout {
                                id: deletionRow
                                Layout.fillWidth: true
                                columns: width >= 560 ? 2 : 1
                                columnSpacing: 24
                                rowSpacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.pendingDeletionId !== ""
                                              ? qsTr("Deletion scheduled")
                                              : qsTr("Delete my dictation data…")
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.pendingDeletionId !== ""
                                              ? qsTr("Kivi will wipe your dictation data on %1. You can cancel until then.")
                                                    .arg(settingsPage.formatDay(backend.pendingDeletionPurgeAt))
                                              : qsTr("Kivi wipes your dictation data from Sarvam's servers in 7 days. Deletion removes history from this computer when it completes.")
                                        color: shell.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Item {
                                    Layout.preferredWidth: 320
                                    Layout.fillWidth: deletionRow.columns === 1
                                    implicitHeight: Math.max(scheduleDeletionButton.implicitHeight,
                                                             cancelDeletionButton.implicitHeight)
                                    Button {
                                        id: cancelDeletionButton
                                        objectName: "cancelDeletionButton"
                                        visible: backend.pendingDeletionId !== ""
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        flat: true
                                        text: qsTr("Cancel deletion")
                                        enabled: backend.privacyLoaded && !backend.privacyLoading
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.cancelDeletion()
                                    }
                                    Button {
                                        id: scheduleDeletionButton
                                        objectName: "scheduleDeletionButton"
                                        visible: backend.pendingDeletionId === ""
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        flat: true
                                        text: qsTr("Schedule deletion…")
                                        enabled: backend.privacyLoaded && !backend.privacyLoading
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: {
                                            shell.confirmation.clearAll = false;
                                            shell.confirmation.shortcutDelete = false;
                                            shell.confirmation.dictionaryDelete = false;
                                            shell.confirmation.memoryForget = false;
                                            shell.confirmation.privacyDelete = true;
                                            shell.confirmation.open();
                                        }
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Organization policy")
                                color: shell.muted
                                font.pixelSize: 12
                            }

                            GridLayout {
                                id: orgTrainingRow
                                Layout.fillWidth: true
                                columns: width >= 560 ? 2 : 1
                                columnSpacing: 24
                                rowSpacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Don't use dictation data to train AI models")
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: settingsPage.orgPolicyCaption(backend.orgCanEdit, false)
                                        color: shell.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Item {
                                    Layout.preferredWidth: 320
                                    Layout.fillWidth: orgTrainingRow.columns === 1
                                    implicitHeight: orgTrainingSwitch.implicitHeight
                                    Switch {
                                        id: orgTrainingSwitch
                                        objectName: "orgTrainingSwitch"
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        Accessible.name: qsTr("Don't use dictation data to train AI models")
                                        checked: backend.orgTrainingOptOut || backend.orgEnforceZdr
                                        enabled: backend.privacyLoaded && !backend.privacyLoading && backend.orgRoleKnown
                                                 && backend.orgPolicyKnown && backend.orgCanEdit && !backend.orgEnforceZdr
                                        Material.roundedScale: theme.radius
                                        onToggled: backend.setOrgTrainingOptOut(checked)
                                    }
                                }
                            }

                            GridLayout {
                                id: orgZdrRow
                                Layout.fillWidth: true
                                columns: width >= 560 ? 2 : 1
                                columnSpacing: 24
                                rowSpacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Apply zero data retention")
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: settingsPage.orgPolicyCaption(backend.orgCanEdit, true)
                                        color: shell.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Item {
                                    Layout.preferredWidth: 320
                                    Layout.fillWidth: orgZdrRow.columns === 1
                                    implicitHeight: orgZdrSwitch.implicitHeight
                                    Switch {
                                        id: orgZdrSwitch
                                        objectName: "orgZdrSwitch"
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        Accessible.name: qsTr("Apply zero data retention")
                                        checked: backend.orgEnforceZdr
                                        enabled: backend.privacyLoaded && !backend.privacyLoading && backend.orgRoleKnown
                                                 && backend.orgPolicyKnown && backend.orgCanEdit
                                        Material.roundedScale: theme.radius
                                        onToggled: backend.setOrgEnforceZdr(checked)
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Button {
                                    objectName: "privacyPolicyButton"
                                    text: qsTr("Privacy policy")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: Qt.openUrlExternally("https://heykivi.ai/privacy")
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                id: planSection
                objectName: "planSection"
                Layout.fillWidth: true
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        text: qsTr("Plan & billing")
                        color: shell.muted
                        font.pixelSize: 13
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        objectName: "planRefreshButton"
                        text: qsTr("Refresh")
                        flat: true
                        enabled: backend.signedIn && settingsPage.planUsage.loading !== true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: backend.refreshUsage()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: planContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    ColumnLayout {
                        id: planContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        Label {
                            visible: !backend.signedIn
                            Layout.fillWidth: true
                            text: qsTr("Sign in to see your plan and usage")
                            color: shell.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Label {
                            visible: backend.signedIn && settingsPage.planUsage.loaded !== true
                                     && settingsPage.planUsage.loading === true
                            Layout.fillWidth: true
                            text: qsTr("Loading usage…")
                            color: shell.muted
                            font.pixelSize: 13
                        }
                        Label {
                            visible: backend.signedIn && settingsPage.planUsage.loaded !== true
                                     && settingsPage.planUsage.loading !== true
                            Layout.fillWidth: true
                            text: (settingsPage.planUsage.error || "") !== ""
                                  ? settingsPage.planUsage.error : qsTr("Usage unavailable")
                            color: shell.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }

                        ColumnLayout {
                            visible: backend.signedIn && settingsPage.planUsage.loaded === true
                            Layout.fillWidth: true
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("Kivi")
                                    font.pixelSize: 22
                                    font.family: theme.displayFont
                                }
                                Label {
                                    text: settingsPage.planUsage.plan || qsTr("Plan unavailable")
                                    color: theme.colors.accentText || theme.accent
                                    font.pixelSize: 22
                                    font.family: theme.displayFont
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    visible: (settingsPage.planUsage.remainingText || "") !== ""
                                    text: settingsPage.planUsage.remainingText || ""
                                    color: shell.muted
                                    font.pixelSize: 12
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: settingsPage.planUsage.usageText || ""
                                color: theme.foreground
                                wrapMode: Text.Wrap
                                font.pixelSize: 16
                            }
                            Rectangle {
                                objectName: "planUsageBar"
                                visible: settingsPage.planUsage.hasLimit === true
                                Layout.fillWidth: true
                                Layout.preferredHeight: 6
                                radius: 3
                                color: theme.colors.border1 || theme.colors.selection
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, Number(settingsPage.planUsage.fraction || 0)))
                                    height: parent.height
                                    radius: 3
                                    color: settingsPage.planUsage.high === true
                                           ? shell.danger
                                           : (theme.colors.accentText || theme.accent)
                                }
                            }
                            Label {
                                visible: (settingsPage.planUsage.resetLine || "") !== ""
                                Layout.fillWidth: true
                                text: settingsPage.planUsage.resetLine || ""
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: settingsPage.planUsage.limitReached === true
                                         && (settingsPage.planUsage.limitText || "") !== ""
                                Layout.fillWidth: true
                                text: settingsPage.planUsage.limitText || ""
                                color: shell.danger
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 32
                                ColumnLayout {
                                    spacing: 2
                                    Label {
                                        text: qsTr("Words")
                                        color: shell.muted
                                        font.pixelSize: 11
                                    }
                                    Label {
                                        text: settingsPage.planUsage.wordsBenefit || qsTr("Unavailable")
                                        color: theme.foreground
                                        font.pixelSize: 13
                                    }
                                }
                                ColumnLayout {
                                    spacing: 2
                                    Label {
                                        text: qsTr("Dictations")
                                        color: shell.muted
                                        font.pixelSize: 11
                                    }
                                    Label {
                                        text: qsTr("Up to 1 hour each")
                                        color: theme.foreground
                                        font.pixelSize: 13
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }
                            Label {
                                visible: settingsPage.planUsage.licenceActive === true
                                Layout.fillWidth: true
                                text: settingsPage.planUsage.licenceText || ""
                                color: theme.colors.accentText || theme.accent
                                font.pixelSize: 13
                            }
                            Label {
                                visible: (settingsPage.planUsage.licenceNote || "") !== ""
                                Layout.fillWidth: true
                                text: settingsPage.planUsage.licenceNote || ""
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                id: accountSection
                objectName: "accountSection"
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("Account")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: accountRow.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, theme.radius)

                    RowLayout {
                        id: accountRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: backend.signedIn
                                          ? (backend.name !== "" ? backend.name : backend.email)
                                          : qsTr("Not signed in")
                                    font.pixelSize: 15
                                    elide: Text.ElideRight
                                }
                                Label {
                                    objectName: "accountPlanBadge"
                                    visible: backend.signedIn
                                             && (settingsPage.planUsage.plan || "") !== ""
                                             && (settingsPage.planUsage.plan || "").toLowerCase() !== "free"
                                    text: settingsPage.planUsage.plan || ""
                                    color: theme.colors.accentText || theme.accent
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: backend.signedIn && backend.email !== ""
                                text: backend.email
                                color: shell.muted
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: backend.signedIn
                                text: qsTr("Personal workspace")
                                color: shell.muted
                                font.pixelSize: 11
                            }
                        }
                        Button {
                            text: qsTr("Sign out")
                            flat: true
                            enabled: backend.signedIn
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: backend.signOut()
                        }
                    }
                }
            }
        }
    }
}
