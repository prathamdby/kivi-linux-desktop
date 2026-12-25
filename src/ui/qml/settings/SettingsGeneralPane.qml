import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

SettingsPane {
    id: pane
    title: "General"

    property string appearance: "system" // "light", "dark" or "system"
    property string openAtRestartState: "loading" // "loading", "on", "off" or "unreadable"
    property bool openAtRestartBusy: false
    property string openAtRestartError: ""
    property int idleTimeoutSecs: 180
    property bool reduceAnimation: false
    property bool welcomeReplayAvailable: true
    property string languageHint: ""
    property var languageOptions: [
        { label: "Auto-detect", value: "" },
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
    property string stylePreset: ""
    property var styleOptions: [
        { label: "Account default", value: "" },
        { label: "Verbatim", value: "verbatim" },
        { label: "Casual", value: "casual" },
        { label: "Formal", value: "formal" },
        { label: "Transliteration", value: "transliteration" }
    ]
    // Where the other Linux-only rows are mounted.
    property alias linuxRows: linuxColumn.data

    signal appearanceSelected(string value)
    signal openAtRestartRequested(bool enabled)
    signal idleTimeoutSelected(int seconds)
    signal reduceAnimationToggled(bool on)
    signal replayRequested()
    signal languageSelected(string value)
    signal styleSelected(string value)

    readonly property var idleOptions: {
        const presets = [2, 3, 5, 10, 15, 30].map(m => ({ label: m + " min", value: m * 60 }));
        if (!presets.some(option => option.value === idleTimeoutSecs)) {
            const minutes = Math.round(idleTimeoutSecs / 6) / 10;
            presets.unshift({ label: "Custom (" + minutes + " min)", value: idleTimeoutSecs });
        }
        return presets;
    }

    function indexOf(options, value) {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === value)
                return i;
        }
        return 0;
    }

    component Choice: ComboBox {
        id: choice
        property var options: []
        property var value
        signal picked(var value)
        model: options
        textRole: "label"
        currentIndex: pane.indexOf(options, value)
        Material.roundedScale: theme.radius
        onActivated: index => {
            const chosen = options[index].value;
            currentIndex = Qt.binding(() => pane.indexOf(choice.options, choice.value));
            picked(chosen);
        }
    }

    SettingsSection {
        title: "Appearance"
        note: "The orb and its transcript box follow this too."

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            Layout.topMargin: 12
            Layout.bottomMargin: 4
            spacing: 16
            uniformCellSizes: true

            Repeater {
                model: [
                    { value: "light", label: "Light" },
                    { value: "dark", label: "Dark" },
                    { value: "system", label: "System" }
                ]

                AbstractButton {
                    id: card
                    required property var modelData
                    readonly property bool selected: pane.appearance === modelData.value
                    objectName: "Settings.Appearance." + modelData.label
                    Layout.fillWidth: true
                    implicitHeight: 114
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checkable: true
                    Accessible.checked: selected
                    Accessible.onPressAction: pane.appearanceSelected(modelData.value)
                    ToolTip.visible: hovered
                    ToolTip.text: "Appearance: " + modelData.label
                    onClicked: pane.appearanceSelected(modelData.value)

                    contentItem: Column {
                        spacing: 8

                        Item {
                            width: parent.width
                            height: 88

                            Canvas {
                                anchors.fill: parent
                                property string variant: card.modelData.value
                                onWidthChanged: requestPaint()
                                onPaint: {
                                    // Preview colours are fixed so each card looks
                                    // the same in either theme.
                                    const light = { canvas: "#FAFAFA", rail: "#F3F3F3", line: "#E4E4E5",
                                                    bar: "#CECED0", selected: "#8A8A8D", orb: "#06070E" };
                                    const dark = { canvas: "#0A0A0A", rail: "#000000", line: "#242424",
                                                   bar: "#333333", selected: "#8C8C8C", orb: "#F5F5F5" };
                                    const ctx = getContext("2d");
                                    ctx.reset();
                                    const draw = tone => {
                                        const rail = width * 0.3;
                                        ctx.fillStyle = tone.canvas;
                                        ctx.fillRect(0, 0, width, height);
                                        ctx.fillStyle = tone.rail;
                                        ctx.fillRect(0, 0, rail, height);
                                        ctx.fillStyle = tone.line;
                                        ctx.fillRect(rail, 0, 1, height);
                                        for (let i = 0; i < 5; ++i) {
                                            ctx.fillStyle = i === 0 ? tone.selected : tone.bar;
                                            if (i < 3)
                                                ctx.fillRect(6, 8 + i * 7, Math.max(0, rail - 12), 4);
                                            else
                                                ctx.fillRect(rail + 8, 8 + (i - 3) * 10,
                                                             Math.max(0, (width - rail - 16) * (i === 4 ? 0.7 : 1)), 5);
                                        }
                                        ctx.fillStyle = tone.orb;
                                        ctx.beginPath();
                                        ctx.arc(width - 14.5, 74.5, 5.5, 0, 2 * Math.PI);
                                        ctx.fill();
                                    };
                                    ctx.beginPath();
                                    ctx.roundedRect(0, 0, width, height, 10, 10);
                                    ctx.clip();
                                    draw(variant === "dark" ? dark : light);
                                    if (variant === "system") {
                                        ctx.beginPath();
                                        ctx.moveTo(width, 0);
                                        ctx.lineTo(width, height);
                                        ctx.lineTo(0, height);
                                        ctx.closePath();
                                        ctx.clip();
                                        draw(dark);
                                    }
                                }
                            }
                            Rectangle {
                                objectName: "appearanceRing"
                                anchors.fill: parent
                                radius: 10
                                color: "transparent"
                                border.width: card.selected || card.visualFocus ? 2 : 1
                                border.color: card.selected || card.visualFocus ? theme.accent
                                              : card.hovered ? theme.colors.border2 : theme.colors.border1
                            }
                        }

                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 6

                            Rectangle {
                                visible: card.selected
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: theme.colors.accentText
                            }
                            Label {
                                text: card.modelData.label
                                color: card.selected ? theme.foreground : theme.colors.inkSecondary
                                font.pixelSize: 13
                                font.weight: card.selected ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                    background: null
                }
            }
        }
    }

    SettingsSection {
        title: "Language and style"

        SettingsRow {
            label: "Language"
            caption: "Leave the language empty to let Kivi detect it"
            Choice {
                objectName: "languageBox"
                Accessible.name: "Language"
                implicitWidth: 220
                options: pane.languageOptions
                value: pane.languageHint
                onPicked: value => pane.languageSelected(value)
            }
        }
        SettingsRow {
            label: "Style"
            caption: "Per-app styles from your account still apply unless you choose one here"
            Choice {
                objectName: "styleBox"
                Accessible.name: "Style"
                implicitWidth: 220
                options: pane.styleOptions
                value: pane.stylePreset
                onPicked: value => pane.styleSelected(value)
            }
        }
    }

    SettingsSection {
        title: "Behavior"

        SettingsRow {
            objectName: "Settings.Control.open_at_restart"
            label: "Open at restart"
            caption: "Open Kivi automatically when you log in."

            ColumnLayout {
                Layout.maximumWidth: 240
                spacing: 4

                SettingsSwitch {
                    objectName: "openAtRestartSwitch"
                    Layout.alignment: Qt.AlignRight
                    Accessible.name: "Open at restart"
                    on: pane.openAtRestartState === "on"
                    enabled: !pane.openAtRestartBusy
                             && (pane.openAtRestartState === "on" || pane.openAtRestartState === "off")
                    onRequested: value => pane.openAtRestartRequested(value)
                }
                Label {
                    objectName: "openAtRestartError"
                    visible: text !== ""
                    Layout.fillWidth: true
                    Layout.maximumWidth: 240
                    text: pane.openAtRestartError !== "" ? pane.openAtRestartError
                          : pane.openAtRestartState === "unreadable" ? "Couldn't read startup settings." : ""
                    color: theme.colors.stateError
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignRight
                }
            }
        }
        SettingsRow {
            objectName: "Settings.Control.inactivity_timeout"
            label: "Inactivity timeout"
            caption: "End a session after this long with no speech."
            info: "The timer only runs while the mic is open and silent. A take you are speaking is never cut short."

            Choice {
                objectName: "idleTimeoutBox"
                Accessible.name: "Inactivity timeout"
                implicitWidth: 180
                options: pane.idleOptions
                value: pane.idleTimeoutSecs
                onPicked: value => pane.idleTimeoutSelected(value)
            }
        }
        SettingsRow {
            objectName: "Settings.Control.reduce_animation"
            label: "Reduce animation"
            caption: "Calms the orb, box, and pill motion for a snappier feel."

            SettingsSwitch {
                objectName: "reduceAnimationSwitch"
                Accessible.name: "Reduce animation"
                on: pane.reduceAnimation
                onRequested: value => pane.reduceAnimationToggled(value)
            }
        }
    }

    SettingsSection {
        title: "Getting started"
        visible: pane.welcomeReplayAvailable

        SettingsRow {
            objectName: "Settings.Control.welcome_demo"
            label: "Welcome demo"
            caption: "Replay the first-run walkthrough."

            SettingsButton {
                objectName: "replayButton"
                text: "Replay"
                onClicked: pane.replayRequested()
            }
        }
    }

    ColumnLayout {
        id: linuxColumn
        Layout.fillWidth: true
        spacing: 0
    }
}
