import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."
import "PillLook.js" as PillLook
import "Corners.js" as Corners

ColumnLayout {
    id: root
    objectName: "pillSettings"

    property string pillVisibility: "show"
    property string pillPosition: "bottom"
    property real pillScale: 1.3
    property real pillWaveSpeed: 24
    property string pillAccent: "paper"
    property bool movable: true
    property bool tooltips: false
    property bool pasteVisibilityBox: false
    property bool sounds: true
    property bool reduceMotion: false
    property bool light: theme.light

    readonly property var defaults: ({
        pillVisibility: "show",
        pillPosition: "bottom",
        pillScale: 1.3,
        pillWaveSpeed: 24,
        pillAccent: "paper",
        movable: true,
        tooltips: false,
        pasteVisibilityBox: false,
        sounds: true
    })

    readonly property var visibilityOptions: [
        { label: qsTr("Always"), value: "show" },
        { label: qsTr("While talking"), value: "auto" },
        { label: qsTr("Never"), value: "hide" }
    ]

    readonly property var positionOptions: [
        { label: qsTr("Top center"), value: "top" },
        { label: qsTr("Bottom center"), value: "bottom" }
    ]

    readonly property var accentOptions: [
        { label: qsTr("Amber (today)"), value: "amber" },
        { label: qsTr("Off-white"), value: "white" },
        { label: qsTr("Silver"), value: "silver" },
        { label: qsTr("Paper"), value: "paper" },
        { label: qsTr("Pistachio"), value: "pistachio" },
        { label: qsTr("Sky"), value: "sky" },
        { label: qsTr("Lilac"), value: "lilac" },
        { label: qsTr("Butter"), value: "butter" },
        { label: qsTr("Tomato"), value: "tomato" }
    ]

    property string shownVisibility: pillVisibility
    property string shownPosition: pillPosition === "top" ? "top" : "bottom"
    property real shownScale: pillScale
    property real shownWaveSpeed: pillWaveSpeed
    property string shownAccent: pillAccent
    property bool resetting: false

    signal pillVisibilityChangeRequested(string value)
    signal pillPositionChangeRequested(string value)
    signal pillScalePreviewRequested(real value)
    signal pillScaleChangeRequested(real value)
    signal pillWaveSpeedPreviewRequested(real value)
    signal pillWaveSpeedChangeRequested(real value)
    signal pillAccentChangeRequested(string value)
    signal movableChangeRequested(bool value)
    signal tooltipsChangeRequested(bool value)
    signal pasteVisibilityBoxChangeRequested(bool value)
    signal soundsChangeRequested(bool value)
    signal soundsPreviewRequested()

    spacing: 24
    Layout.fillWidth: true
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.foreground: theme.foreground
    Material.background: theme.background

    function visibilityCaption(value) {
        if (value === "auto")
            return qsTr("Appears when you start a take and hides when you’re done.");
        if (value === "hide")
            return qsTr("Hidden. The Kivi key still works everywhere.");
        return qsTr("Rests on screen and wakes when you hover.");
    }

    function scaleCaption(value) {
        return qsTr("%1 % of the app’s pill").arg(Math.round(value * 100));
    }

    function waveSpeedCaption(value) {
        const speed = Math.max(8, Math.min(48, value));
        return qsTr("%1 pt a second. Lines cross the pill in about %2 s.")
            .arg(Math.round(speed))
            .arg((46.0 / speed).toFixed(1));
    }

    function accentLabel(value) {
        for (let i = 0; i < accentOptions.length; ++i) {
            if (accentOptions[i].value === value)
                return accentOptions[i].label;
        }
        return accentOptions[3].label;
    }

    function accentCaption(value) {
        return qsTr("%1. Try a take after picking.").arg(accentLabel(value));
    }

    function selectAccent(value) {
        shownAccent = value;
        root.pillAccentChangeRequested(value);
    }

    function resetPane() {
        resetting = true;
        scaleSlider.value = defaults.pillScale;
        speedSlider.value = defaults.pillWaveSpeed;
        resetting = false;
        shownVisibility = defaults.pillVisibility;
        shownPosition = defaults.pillPosition;
        shownScale = defaults.pillScale;
        shownWaveSpeed = defaults.pillWaveSpeed;
        shownAccent = defaults.pillAccent;
        root.pillVisibilityChangeRequested(defaults.pillVisibility);
        root.pillPositionChangeRequested(defaults.pillPosition);
        root.pillScalePreviewRequested(defaults.pillScale);
        root.pillScaleChangeRequested(defaults.pillScale);
        root.pillWaveSpeedPreviewRequested(defaults.pillWaveSpeed);
        root.pillWaveSpeedChangeRequested(defaults.pillWaveSpeed);
        root.pillAccentChangeRequested(defaults.pillAccent);
        root.movableChangeRequested(defaults.movable);
        root.tooltipsChangeRequested(defaults.tooltips);
        root.pasteVisibilityBoxChangeRequested(defaults.pasteVisibilityBox);
        root.soundsChangeRequested(defaults.sounds);
    }

    onPillVisibilityChanged: shownVisibility = pillVisibility
    onPillPositionChanged: shownPosition = pillPosition === "top" ? "top" : "bottom"
    onPillScaleChanged: {
        shownScale = pillScale;
        if (!scaleDebounce.running && Math.abs(scaleSlider.value - pillScale) >= 0.001)
            scaleSlider.value = pillScale;
    }
    onPillWaveSpeedChanged: {
        shownWaveSpeed = pillWaveSpeed;
        if (!waveSpeedDebounce.running && Math.abs(speedSlider.value - pillWaveSpeed) >= 0.001)
            speedSlider.value = pillWaveSpeed;
    }
    onPillAccentChanged: shownAccent = pillAccent

    Timer {
        id: scaleDebounce
        interval: 150
        onTriggered: root.pillScaleChangeRequested(scaleSlider.value)
    }

    Timer {
        id: waveSpeedDebounce
        interval: 150
        onTriggered: root.pillWaveSpeedChangeRequested(speedSlider.value)
    }

    PillPlacementStage {
        id: stage
        objectName: "orbPlacementStage"
        Layout.fillWidth: true
        pillScale: root.shownScale
        accent: root.shownAccent
        waveSpeed: root.shownWaveSpeed
        position: root.shownPosition
        hidden: root.shownVisibility === "hide"
        reduceMotion: root.reduceMotion
        light: root.light
        onPositionChangeRequested: (value) => {
            root.shownPosition = value;
            root.pillPositionChangeRequested(value);
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            text: qsTr("Shape & place")
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
        }

        Rectangle {
            objectName: "shapeCard"
            Layout.fillWidth: true
            implicitHeight: shapeContent.implicitHeight + 32
            color: theme.colors.surface1 || theme.background
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            radius: Corners.row

            ColumnLayout {
                id: shapeContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 14

                PillSettingRow {
                    id: pillSizeRow
                    objectName: "pillSizeRow"
                    title: qsTr("Pill size")
                    caption: root.scaleCaption(scaleSlider.value)

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Slider {
                            id: scaleSlider
                            objectName: "pillSizeSlider"
                            Layout.preferredWidth: 180
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Pill size")
                            from: 0.8
                            to: 1.6
                            stepSize: 0.05
                            value: root.pillScale
                            onValueChanged: {
                                if (root.resetting || Math.abs(value - root.pillScale) < 0.001)
                                    return;
                                root.shownScale = value;
                                root.pillScalePreviewRequested(value);
                                scaleDebounce.restart();
                            }
                        }
                        Button {
                            id: scaleReset
                            objectName: "pillSizeResetButton"
                            text: qsTr("Reset")
                            flat: true
                            enabled: Math.abs(scaleSlider.value - root.defaults.pillScale) >= 0.001
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Corners.square
                            Accessible.name: qsTr("Reset")
                            onClicked: scaleSlider.value = root.defaults.pillScale
                        }
                    }
                }

                PillSettingRow {
                    id: hairlineSpeedRow
                    objectName: "hairlineSpeedRow"
                    title: qsTr("Hairline speed")
                    caption: root.waveSpeedCaption(speedSlider.value)

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Slider {
                            id: speedSlider
                            objectName: "hairlineSpeedSlider"
                            Layout.preferredWidth: 180
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Hairline speed")
                            from: 8
                            to: 48
                            stepSize: 2
                            value: root.pillWaveSpeed
                            onValueChanged: {
                                if (root.resetting || Math.abs(value - root.pillWaveSpeed) < 0.001)
                                    return;
                                root.shownWaveSpeed = value;
                                root.pillWaveSpeedPreviewRequested(value);
                                waveSpeedDebounce.restart();
                            }
                        }
                        Button {
                            id: speedReset
                            objectName: "hairlineSpeedResetButton"
                            text: qsTr("Reset")
                            flat: true
                            enabled: Math.abs(speedSlider.value - root.defaults.pillWaveSpeed) >= 0.001
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Corners.square
                            Accessible.name: qsTr("Reset")
                            onClicked: speedSlider.value = root.defaults.pillWaveSpeed
                        }
                    }
                }

                PillSettingRow {
                    id: accentRow
                    objectName: "accentRow"
                    title: qsTr("Accent while speaking")
                    caption: root.accentCaption(root.shownAccent)

                    Row {
                        id: accentSwatches
                        objectName: "accentSwatches"
                        spacing: 7

                        Repeater {
                            model: root.accentOptions
                            delegate: Button {
                                id: swatch
                                required property var modelData
                                readonly property bool selected: modelData.value === root.shownAccent
                                width: 24
                                height: 24
                                padding: 0
                                topInset: 0
                                bottomInset: 0
                                leftInset: 0
                                rightInset: 0
                                flat: true
                                focusPolicy: Qt.StrongFocus
                                Accessible.name: modelData.label
                                background: Item {
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 18
                                        height: 18
                                        radius: width / 2
                                        color: PillLook.accentColor(swatch.modelData.value)
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: width / 2
                                        color: "transparent"
                                        border.width: 1.5
                                        border.color: theme.colors.foreground || theme.foreground
                                        opacity: swatch.selected ? 0.85 : 0.0
                                    }
                                }
                                contentItem: Item {}
                                onClicked: root.selectAccent(modelData.value)

                                HintTip {
                                    visible: swatch.hovered
                                    text: swatch.modelData.label
                                    delay: 250
                                    cornerRadius: Corners.control
                                }
                            }
                        }
                    }
                }

                PillSettingRow {
                    id: showOrbRow
                    objectName: "showOrbRow"
                    title: qsTr("Show the orb")
                    caption: root.visibilityCaption(root.shownVisibility)

                    PillSegmented {
                        objectName: "showOrbControl"
                        Layout.fillWidth: true
                        options: root.visibilityOptions
                        value: root.shownVisibility
                        accessibleName: qsTr("Show the orb")
                        onActivated: (value) => {
                            root.shownVisibility = value;
                            root.pillVisibilityChangeRequested(value);
                        }
                    }
                }

                PillSettingRow {
                    id: positionRow
                    objectName: "positionRow"
                    title: qsTr("Position")
                    caption: qsTr("Pin the pill to the top or bottom center of the active screen")

                    ComboBox {
                        id: positionBox
                        objectName: "positionBox"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("Position")
                        model: root.positionOptions
                        textRole: "label"
                        valueRole: "value"
                        currentIndex: root.shownPosition === "top" ? 0 : 1
                        background: Rectangle {
                            implicitWidth: 120
                            implicitHeight: 40
                            radius: height / 2
                            color: theme.colors.surface1 || theme.background
                            border.width: positionBox.activeFocus ? 2 : 1
                            border.color: positionBox.activeFocus ? theme.accent
                                          : positionBox.hovered ? theme.foreground
                                          : (theme.colors.border1 || theme.colors.hairline || theme.foreground)
                        }
                        popup.padding: 4
                        popup.verticalPadding: 4
                        popup.background: Rectangle {
                            radius: Corners.menu
                            color: theme.colors.surface2 || theme.background
                            border.width: 1
                            border.color: theme.colors.border1 || theme.colors.hairline || theme.foreground
                        }
                        delegate: MenuItem {
                            id: choice
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            text: modelData.label
                            highlighted: positionBox.highlightedIndex === index
                            Material.foreground: positionBox.currentIndex === index
                                                 ? positionBox.Material.accent : positionBox.Material.foreground
                            background: Rectangle {
                                implicitHeight: choice.Material.menuItemHeight
                                radius: Corners.menu
                                color: choice.highlighted ? choice.Material.listHighlightColor : "transparent"
                            }
                        }
                        onActivated: {
                            const value = root.positionOptions[currentIndex].value;
                            root.shownPosition = value;
                            root.pillPositionChangeRequested(value);
                        }
                    }
                }

                PillSettingRow {
                    id: pasteVisibilityRow
                    objectName: "pasteVisibilityBoxRow"
                    title: qsTr("Paste visibility · orb box")
                    caption: qsTr("Open the box when Kivi cannot confirm a paste landed.")
                    info: qsTr("The copy key remains available either way.")

                    Switch {
                        id: pasteVisibilitySwitch
                        objectName: "pasteVisibilityBoxSwitch"
                        Layout.alignment: Qt.AlignLeft
                        Accessible.name: qsTr("Paste visibility · orb box")
                        checked: root.pasteVisibilityBox
                        onCheckedChanged: {
                            if (checked !== root.pasteVisibilityBox)
                                root.pasteVisibilityBoxChangeRequested(checked);
                        }
                    }
                }

                PillSettingRow {
                    id: movableRow
                    objectName: "movableRow"
                    title: qsTr("Free to drag")
                    caption: qsTr("Turn off to pin the orb in place.")

                    Switch {
                        id: movableSwitch
                        objectName: "movableSwitch"
                        Layout.alignment: Qt.AlignLeft
                        Accessible.name: qsTr("Free to drag")
                        checked: root.movable
                        onCheckedChanged: {
                            if (checked !== root.movable)
                                root.movableChangeRequested(checked);
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            text: qsTr("Feedback")
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
        }

        Rectangle {
            objectName: "feedbackCard"
            Layout.fillWidth: true
            implicitHeight: feedbackContent.implicitHeight + 32
            color: theme.colors.surface1 || theme.background
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            radius: Corners.row

            ColumnLayout {
                id: feedbackContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 14

                PillSettingRow {
                    id: tooltipsRow
                    objectName: "tooltipsRow"
                    title: qsTr("Tooltips")
                    caption: qsTr("The hint pill under the orb.")

                    Switch {
                        id: tooltipsSwitch
                        objectName: "tooltipsSwitch"
                        Layout.alignment: Qt.AlignLeft
                        Accessible.name: qsTr("Tooltips")
                        checked: root.tooltips
                        onCheckedChanged: {
                            if (checked !== root.tooltips)
                                root.tooltipsChangeRequested(checked);
                        }
                    }
                }

                PillSettingRow {
                    id: soundsRow
                    objectName: "soundsRow"
                    title: qsTr("Sounds")
                    caption: qsTr("Tones when recording starts, stops, or finishes.")

                    Switch {
                        id: soundsSwitch
                        objectName: "soundsSwitch"
                        Layout.alignment: Qt.AlignLeft
                        Accessible.name: qsTr("Sounds")
                        checked: root.sounds
                        onCheckedChanged: {
                            if (checked === root.sounds)
                                return;
                            root.soundsChangeRequested(checked);
                            if (checked)
                                root.soundsPreviewRequested();
                        }
                    }
                }
            }
        }
    }
}
