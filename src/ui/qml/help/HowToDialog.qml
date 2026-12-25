import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "HowToScript.js" as HowToScript
import "HowToTimeline.js" as HowToTimeline
import "../welcome/Chords.mjs" as Chords
import ".."

Popup {
    id: root

    property int tabIndex: 0
    property string desktop: ""
    property string talkChord: ""
    property string heyKiviChord: ""
    property var kiviKeycaps
    property var heyKiviKeycaps
    property bool holdable: true
    property bool escCancels: true
    property bool reducedMotion: false

    readonly property string tabKey: {
        var index = Math.max(0, Math.min(2, Math.round(tabIndex)));
        return HowToTimeline.Tabs[index];
    }
    readonly property var suppliedKivi: (kiviKeycaps && kiviKeycaps.length > 0)
            ? kiviKeycaps
            : Chords.keys(talkChord.length > 0 ? talkChord : Chords.defaultTalk(desktop))
    readonly property var suppliedHey: (heyKiviKeycaps === undefined || heyKiviKeycaps === null)
            ? Chords.keys(heyKiviChord.length > 0 ? heyKiviChord : Chords.defaultHeyKivi(desktop))
            : heyKiviKeycaps
    readonly property var keys: HowToScript.resolveKeys(suppliedKivi, suppliedHey, holdable, escCancels)
    readonly property var script: HowToScript.script(tabKey, keys)
    readonly property var tipRuns: HowToScript.tip(tabKey, keys)
    readonly property string tipText: HowToScript.tipText(tabKey, keys)
    readonly property var tipTokens: HowToScript.tipTokens(tabKey, keys)

    property var frame: ({ phase: "start", step: -1, keysDown: false })
    property bool caretOn: true
    property real elapsedMs: 0
    property real scheduledAt: 0
    property bool playing: false

    readonly property string phase: frame.phase
    readonly property int currentStep: frame.step
    readonly property bool keysDown: frame.keysDown === true
    readonly property bool caretShown: HowToTimeline.caretShown(frame)
    readonly property bool selected: HowToTimeline.selected(frame)
    readonly property bool newShown: HowToTimeline.newShown(frame)
    readonly property bool listening: HowToTimeline.listening(frame)
    readonly property bool washed: HowToTimeline.washed(frame)
    readonly property bool oldVisible: !newShown
    readonly property bool bubbleVisible: listening
    readonly property bool orbListening: listening
    readonly property bool caretVisible: caretShown && caretOn
    readonly property bool caretBlinkRunning: caretBlinkTimer.running
    readonly property var demoKeys: HowToScript.demoKeys(tabKey, keys, script, currentStep)
    readonly property bool enterStaysOnButton: {
        var win = contentRoot.Window.window;
        var focused = win ? win.activeFocusItem : null;
        var name = focused ? focused.objectName : "";
        return name === "HowTo.PlayAgain" || name === "Dialog.Close";
    }
    readonly property real capRowWidth: capRow.implicitWidth
    readonly property real orbShiftX: Math.max(Math.min(0, 110 - capRowWidth), -114)

    signal closeRequested()

    function stepStatus(index) {
        if (index === currentStep)
            return "current";
        if (index < currentStep)
            return "done";
        return "";
    }

    function stepItemStatus(index) {
        if (index === currentStep)
            return "Current";
        if (index < currentStep)
            return "Done";
        return "";
    }

    function frameAt(ms) {
        return HowToTimeline.at(tabKey, ms);
    }

    function scheduleFrom(elapsed) {
        if (!root.opened || root.reducedMotion) {
            beatTimer.stop();
            playing = false;
            return;
        }
        var list = HowToTimeline.beats(tabKey);
        var next = null;
        for (var i = 0; i < list.length; ++i) {
            if (list[i].at > elapsed) {
                next = list[i];
                break;
            }
        }
        if (!next) {
            beatTimer.stop();
            playing = false;
            return;
        }
        scheduledAt = next.at;
        playing = true;
        beatTimer.interval = Math.max(1, Math.round(next.at - elapsed));
        beatTimer.restart();
    }

    function applyElapsed(ms) {
        if (root.reducedMotion) {
            beatTimer.stop();
            playing = false;
            frame = HowToTimeline.finishedFrame();
            return;
        }
        elapsedMs = Math.max(0, ms);
        frame = HowToTimeline.at(tabKey, elapsedMs);
        if (root.opened)
            scheduleFrom(elapsedMs);
        else {
            beatTimer.stop();
            playing = false;
        }
    }

    function playAgain() {
        beatTimer.stop();
        elapsedMs = 0;
        caretOn = true;
        if (root.reducedMotion) {
            playing = false;
            frame = HowToTimeline.finishedFrame();
            return;
        }
        frame = HowToTimeline.startFrame();
        if (root.opened)
            scheduleFrom(0);
        else
            playing = false;
    }

    function selectTab(index) {
        if (index >= 0 && index < 3 && index !== root.tabIndex)
            root.tabIndex = index;
    }

    function requestClose() {
        if (!root.opened)
            return;
        root.close();
    }

    onOpened: {
        contentRoot.forceActiveFocus();
        root.playAgain();
    }
    onClosed: {
        beatTimer.stop();
        playing = false;
        root.closeRequested();
    }
    onTabIndexChanged: {
        if (root.opened)
            root.playAgain();
        else {
            beatTimer.stop();
            playing = false;
            elapsedMs = 0;
            caretOn = true;
            frame = HowToTimeline.startFrame();
        }
    }
    onKeysChanged: {
        if (root.opened)
            root.playAgain();
    }
    onReducedMotionChanged: {
        if (root.reducedMotion) {
            beatTimer.stop();
            playing = false;
            caretOn = true;
            frame = HowToTimeline.finishedFrame();
        } else if (root.opened) {
            root.playAgain();
        }
    }
    onCaretShownChanged: {
        if (caretShown)
            caretOn = true;
    }

    objectName: "howToDialog"
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    enter: null
    exit: null
    background: Item {}
    anchors.centerIn: Overlay.overlay

    Timer {
        id: beatTimer
        repeat: false
        onTriggered: root.applyElapsed(root.scheduledAt)
    }

    Timer {
        id: caretBlinkTimer
        interval: 500
        repeat: true
        running: root.opened && root.caretShown && !root.reducedMotion
        onTriggered: root.caretOn = !root.caretOn
    }

    contentItem: Item {
        id: contentRoot

        implicitWidth: chrome.implicitWidth
        implicitHeight: chrome.implicitHeight
        focus: true

        Keys.onEscapePressed: function(event) {
            root.requestClose();
            event.accepted = true;
        }

        Shortcut {
            sequences: ["Return", "Enter"]
            enabled: root.opened && !root.enterStaysOnButton
            context: Qt.WindowShortcut
            onActivated: root.requestClose()
        }

        HelpDialogChrome {
            id: chrome
            title: "How to use Kivi"
            dialogId: "Dialog.HowTo"
            cardWidth: 640
            onCloseRequested: root.requestClose()

            Rectangle {
                id: tabTrack
                objectName: "HowTo.Tabs"
                Layout.alignment: Qt.AlignLeft
                Layout.bottomMargin: 14
                implicitWidth: tabRow.implicitWidth + 4
                implicitHeight: 34
                radius: Math.min(9, theme.radius)
                color: theme.colors.background
                border.width: 1
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                Accessible.role: Accessible.PageTabList
                Accessible.name: "Demos"

                Row {
                    id: tabRow
                    x: 2
                    y: 2
                    spacing: 0

                    Repeater {
                        model: HowToScript.TabLabels

                        delegate: AbstractButton {
                            id: tabButton
                            required property var modelData
                            required property int index
                            readonly property bool current: root.tabIndex === index

                            objectName: "HowTo.Tab." + HowToScript.TabKeys[index]
                            implicitWidth: tabLabel.implicitWidth + 28
                            implicitHeight: 30
                            hoverEnabled: true
                            focusPolicy: Qt.StrongFocus
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData
                            Accessible.checkable: true
                            Accessible.checked: current

                            background: Rectangle {
                                radius: Math.min(7, theme.radius)
                                color: tabButton.current
                                       ? (theme.colors.surface2 || theme.background)
                                       : (tabButton.hovered
                                          ? (theme.colors.sideRowHover || theme.colors.selection)
                                          : "transparent")
                                border.width: tabButton.current ? 1 : 0
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                            }

                            contentItem: Label {
                                id: tabLabel
                                text: tabButton.modelData
                                color: tabButton.current
                                       ? theme.foreground
                                       : (theme.colors.inkSecondary || theme.colors.muted)
                                font.pixelSize: 14
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }

                            Keys.priority: Keys.BeforeItem
                            Keys.onPressed: function(event) {
                                if (event.modifiers !== Qt.NoModifier)
                                    return;
                                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    root.requestClose();
                                    event.accepted = true;
                                }
                            }
                            onClicked: root.selectTab(index)
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 20

                Item {
                    id: demo
                    objectName: "HowTo.Demo"
                    Layout.preferredWidth: 316
                    Layout.preferredHeight: 240
                    Layout.alignment: Qt.AlignTop
                    Accessible.ignored: true

                    Rectangle {
                        anchors.fill: parent
                        radius: Math.min(14, theme.radius)
                        color: theme.colors.background
                    }

                    Item {
                        id: appWindow
                        x: 14
                        y: 14
                        width: 288
                        height: 136
                        clip: true

                        Rectangle {
                            anchors.fill: parent
                            radius: Math.min(10, theme.radius)
                            color: theme.colors.surface1 || theme.background
                            border.width: 1
                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        }

                        Item {
                            x: 0
                            y: 0
                            width: parent.width
                            height: 28

                            HelpGlyph {
                                x: 10
                                y: 6
                                size: 16
                                name: root.script.icon
                                color: theme.colors.inkSecondary || theme.colors.muted
                            }

                            Label {
                                x: 32
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.script.app
                                color: theme.colors.inkSecondary || theme.colors.muted
                                font.pixelSize: 12
                            }

                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: theme.colors.hairline || theme.colors.border1
                            }
                        }

                        Item {
                            x: 0
                            y: 28
                            width: parent.width
                            height: parent.height - 28
                            clip: true

                            Item {
                                id: textCanvas
                                x: 12
                                y: 10
                                width: 264

                                Item {
                                    id: oldBlock
                                    width: parent.width
                                    height: Math.max(oldText.implicitHeight, 17)
                                    opacity: root.oldVisible ? 1 : 0
                                    Behavior on opacity {
                                        enabled: root.opened && !root.reducedMotion
                                        NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                                    }

                                    Rectangle {
                                        visible: root.script.before !== ""
                                        x: -2
                                        y: -1
                                        width: Math.min(261, oldText.contentWidth) + 4
                                        height: oldText.implicitHeight + 2
                                        radius: Math.min(3, theme.radius)
                                        color: "#30BCED"
                                        opacity: root.selected ? 0.28 : 0
                                        Behavior on opacity {
                                            enabled: root.opened && !root.reducedMotion
                                            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                                        }
                                    }

                                    Text {
                                        id: oldText
                                        visible: root.script.before !== ""
                                        width: 261
                                        text: root.script.before
                                        color: theme.foreground
                                        font.pixelSize: 14
                                        lineHeight: 1.15
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }

                                    Rectangle {
                                        visible: root.caretShown
                                        x: root.script.before !== "" ? Math.min(261, oldText.contentWidth) + 1 : 0
                                        y: 2
                                        width: 1.5
                                        height: 17
                                        color: theme.foreground
                                        opacity: root.caretVisible ? 1 : 0
                                    }
                                }

                                Item {
                                    id: newBlock
                                    width: parent.width
                                    height: newText.implicitHeight
                                    opacity: root.newShown ? 1 : 0
                                    Behavior on opacity {
                                        enabled: root.opened && !root.reducedMotion
                                        SequentialAnimation {
                                            PauseAnimation {
                                                objectName: "howToNewFadeDelay"
                                                duration: HowToTimeline.newTextFadeDelay(root.newShown, root.phase)
                                            }
                                            NumberAnimation {
                                                objectName: "howToNewFadeMotion"
                                                duration: 200
                                                easing.type: Easing.OutCubic
                                            }
                                        }
                                    }

                                    Rectangle {
                                        x: -2
                                        y: -1
                                        width: 268
                                        height: newText.implicitHeight + 2
                                        radius: Math.min(3, theme.radius)
                                        color: theme.accent
                                        opacity: root.washed ? 0.4 : 0
                                        Behavior on opacity {
                                            enabled: root.opened && !root.reducedMotion
                                            NumberAnimation {
                                                duration: root.phase === "done" ? 900 : 160
                                                easing.type: Easing.OutCubic
                                            }
                                        }
                                    }

                                    Text {
                                        id: newText
                                        width: 264
                                        text: root.script.after
                                        color: theme.foreground
                                        font.pixelSize: 14
                                        lineHeight: 1.15
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }
                                }
                            }
                        }
                    }

                    TextMetrics {
                        id: bubbleMetrics
                        font.pixelSize: 12
                        text: root.script.say
                    }

                    Rectangle {
                        id: bubble
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 52
                        width: Math.min(246, bubbleMetrics.advanceWidth + 26)
                        height: bubbleText.implicitHeight + 14
                        radius: Math.min(14, theme.radius)
                        color: theme.light ? theme.foreground
                                           : (theme.colors.sideRowSelected || theme.colors.surface2 || theme.background)
                        opacity: root.bubbleVisible ? 1 : 0
                        transform: Translate { y: root.bubbleVisible ? 0 : 6 }
                        Behavior on opacity {
                            enabled: root.opened && !root.reducedMotion
                            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                        }

                        Label {
                            id: bubbleText
                            anchors.centerIn: parent
                            width: parent.width - 24
                            text: root.script.say
                            color: theme.light ? (theme.colors.surface2 || "#FAFAFA") : theme.foreground
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }

                    Item {
                        id: orb
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 16
                        width: 60
                        height: 24
                        transform: Translate { x: root.orbShiftX }

                        Rectangle {
                            anchors.fill: parent
                            radius: 12
                            color: "#06070E"
                            border.width: theme.light ? 0 : 1
                            border.color: Qt.rgba(1, 1, 1, 0.14)

                            Repeater {
                                model: 5

                                delegate: Rectangle {
                                    required property int index
                                    x: 16.5 + index * 6
                                    y: (24 - height) / 2
                                    width: 3
                                    height: root.orbBarHeight(index)
                                    radius: 1.5
                                    color: "#FAFAFA"
                                    opacity: root.orbListening ? 1 : 0.55
                                }
                            }
                        }
                    }

                    Row {
                        id: capRow
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.rightMargin: 14
                        anchors.bottomMargin: 14
                        spacing: 0

                        Repeater {
                            model: root.demoKeys

                            delegate: Row {
                                required property var modelData
                                required property int index
                                spacing: 0

                                Item {
                                    visible: index > 0
                                    width: index > 0 ? plusLabel.implicitWidth + 8 : 0
                                    height: 28

                                    Text {
                                        id: plusLabel
                                        anchors.centerIn: parent
                                        text: "+"
                                        color: theme.colors.inkTertiary || theme.colors.inkSecondary || theme.colors.muted
                                        font.pixelSize: 12
                                    }
                                }

                                HelpKeycap {
                                    label: modelData
                                    pressed: root.keysDown
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 4

                    Repeater {
                        model: root.script.steps

                        delegate: Item {
                            id: stepItem
                            required property var modelData
                            required property int index
                            readonly property string status: root.stepStatus(index)
                            readonly property string itemStatus: root.stepItemStatus(index)
                            readonly property string accessibleName: HowToScript.stepAccessibleName(index, modelData)
                            readonly property var tokens: HowToScript.stepTokens(modelData)

                            objectName: "HowTo.Step" + (index + 1)
                            Layout.fillWidth: true
                            implicitHeight: Math.max(36, stepRow.implicitHeight + 8)
                            Accessible.role: Accessible.StaticText
                            Accessible.name: accessibleName
                            Accessible.description: itemStatus

                            Rectangle {
                                anchors.fill: parent
                                radius: Math.min(10, theme.radius)
                                color: theme.colors.background
                                opacity: stepItem.status === "current" ? 1 : 0
                                Behavior on opacity {
                                    enabled: root.opened && !root.reducedMotion
                                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                                }
                            }

                            RowLayout {
                                id: stepRow
                                x: 10
                                y: 4
                                width: parent.width - 20
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    Layout.alignment: Qt.AlignTop
                                    radius: 10
                                    color: stepItem.status === "current"
                                           ? theme.foreground
                                           : (stepItem.status === "done"
                                              ? theme.accent
                                              : (theme.colors.sideRowSelected || theme.colors.selection))

                                    Label {
                                        anchors.centerIn: parent
                                        text: String(stepItem.index + 1)
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: stepItem.status === "current"
                                               ? (theme.colors.surface1 || theme.background)
                                               : (stepItem.status === "done"
                                                  ? theme.accentForeground
                                                  : (theme.colors.inkSecondary || theme.colors.muted))
                                    }
                                }

                                HelpTokenFlow {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    tokens: stepItem.tokens
                                    fontSize: 13
                                }
                            }
                        }
                    }
                }
            }

            Item {
                id: tipItem
                objectName: "HowTo.Tip"
                visible: root.tipText !== ""
                Layout.fillWidth: true
                Layout.topMargin: 14
                implicitHeight: visible ? tipFlow.implicitHeight : 0
                Accessible.role: Accessible.StaticText
                Accessible.name: HowToScript.spoken(root.tipText)

                HelpTokenFlow {
                    id: tipFlow
                    width: parent.width
                    tokens: root.tipTokens
                    fontSize: 12
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 20
                spacing: 8

                Item { Layout.fillWidth: true }

                AbstractButton {
                    id: playAgainButton
                    objectName: "HowTo.PlayAgain"
                    implicitHeight: 34
                    implicitWidth: playAgainRow.implicitWidth + 28
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: "Play again"
                    Keys.onReturnPressed: function(event) {
                        root.playAgain();
                        event.accepted = true;
                    }
                    Keys.onEnterPressed: function(event) {
                        root.playAgain();
                        event.accepted = true;
                    }

                    background: Rectangle {
                        radius: Math.min(8, theme.radius)
                        color: playAgainButton.hovered || playAgainButton.down
                               ? (theme.colors.sideRowHover || theme.colors.selection)
                               : "transparent"
                    }

                    contentItem: RowLayout {
                        id: playAgainRow
                        spacing: 7

                        HelpGlyph {
                            Layout.alignment: Qt.AlignVCenter
                            name: "retry"
                            size: 15
                            strokeWidth: 1.53
                            color: theme.colors.inkSecondary || theme.colors.muted
                        }

                        Label {
                            Layout.alignment: Qt.AlignVCenter
                            text: "Play again"
                            color: theme.colors.inkSecondary || theme.colors.muted
                            font.pixelSize: 13
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    onClicked: root.playAgain()
                }

                PrimaryButton {
                    id: gotItButton
                    objectName: "HowTo.GotIt"
                    text: "Got it"
                    implicitHeight: 34
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: "Got it"
                    onClicked: root.requestClose()
                }
            }
        }
    }

    function orbBarHeight(index) {
        if (!orbListening)
            return 4;
        var offsets = [0, -0.2, -0.45, -0.12, -0.33];
        return 4 + 10 * (0.5 - 0.5 * Math.cos((0.6 + offsets[index]) / 0.7 * Math.PI));
    }
}
