import QtQuick
import QtQuick.Controls
import "StyleData.mjs" as Data

// "How do you want to sound?" The host saves the choices and answers with
// saveSucceeded() or saveFailed().
Item {
    id: scene

    property var groups: ({}) // {name: active style id} for the groups the account has
    property bool loading: false
    property string firstName: "there"
    property var choices: ({})
    property int tab: 0
    property bool ruled: false
    property bool saving: false
    property bool notSaved: false
    property bool navigable: true

    readonly property var group: Data.GROUPS[tab]
    readonly property bool present: groups[group.name] !== undefined
    readonly property string selected: choices[group.name] || groups[group.name] || "standard"
    readonly property string notice: notSaved
        ? "We couldn’t save your styles right now. You can set them any time in Styles."
        : present ? "" : loading ? "Finding your app groups…" : "You can set this group up later in Styles."

    signal next()
    signal saveRequested(var choices)
    signal backRequested()
    signal skipRequested()

    width: 1180
    height: 760

    function choose(style) {
        choices = Object.assign({}, choices, { [group.name]: style });
        notSaved = false;
    }

    function proceed() {
        if (saving)
            return;
        if (notSaved || Object.keys(choices).length === 0) {
            next();
            return;
        }
        saving = true;
        saveRequested(choices);
    }

    function saveSucceeded() {
        saving = false;
        next();
    }

    function saveFailed() {
        saving = false;
        notSaved = true;
    }

    StageText {
        objectName: "stylesHeading"
        x: 140
        y: 44
        width: 900
        heading: true
        text: "How do you want to sound?"
    }
    StageText {
        x: 140
        y: 108
        width: 900
        color: theme.colors.muted
        text: "Kivi writes a little differently in each kind of app. Pick the version you’d send."
    }

    Rectangle {
        objectName: "stylesTabs"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 160
        width: tabs.width + 8
        height: tabs.height + 8
        radius: height / 2
        color: "transparent"
        border.width: 1
        border.color: theme.colors.border1

        Row {
            id: tabs
            anchors.centerIn: parent
            spacing: 2

            Repeater {
                model: Data.GROUPS

                TextLink {
                    id: tabLink
                    required property var modelData
                    required property int index

                    objectName: "stylesTab" + index
                    height: 40
                    leftPadding: 16
                    rightPadding: 16
                    enabled: !scene.saving
                    text: modelData.name
                    accent: scene.tab === index
                    onClicked: scene.tab = index
                    background: Rectangle {
                        radius: height / 2
                        color: scene.tab === tabLink.index ? theme.colors.accentWash : "transparent"
                        border.width: tabLink.visualFocus ? 2 : 0
                        border.color: theme.accent
                    }
                }
            }
        }
    }

    StageText {
        objectName: "stylesSpoken"
        x: 210
        y: 224
        width: 760
        color: theme.colors.muted
        font.pixelSize: 16
        text: "“" + scene.group.spoken + "”"
        Accessible.name: "You say: " + scene.group.spoken
    }

    Row {
        objectName: "stylesCards"
        x: 134
        y: 296
        spacing: 18

        Repeater {
            model: scene.group.styles

            Button {
                id: card
                required property var modelData
                readonly property bool picked: scene.selected === modelData.id

                objectName: "styleCard " + modelData.id
                width: 292
                padding: 0
                enabled: !scene.saving && scene.present
                onClicked: scene.choose(modelData.id)
                Keys.onReturnPressed: scene.choose(modelData.id)
                Accessible.name: modelData.title + " style"
                Accessible.description: Data.spokenName(scene.ruled && picked
                        ? modelData.ruled : modelData.example, scene.firstName).replace(/\[\[|\]\]|\*\*/g, "")
                ToolTip.text: modelData.help
                ToolTip.visible: hovered
                ToolTip.delay: 500
                background: null
                contentItem: Column {
                    spacing: 10

                    Row {
                        height: 22
                        spacing: 8

                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            color: card.picked ? theme.accent : "transparent"
                            border.width: card.picked ? 0 : 1
                            border.color: theme.colors.muted

                            Text {
                                anchors.centerIn: parent
                                visible: card.picked
                                text: "✓"
                                color: theme.accentForeground
                                font.pixelSize: 11
                            }
                        }
                        Text {
                            text: card.modelData.title.charAt(0).toUpperCase() + card.modelData.title.slice(1)
                            color: card.picked ? theme.accent : theme.foreground
                            font.pixelSize: 15
                            font.weight: Font.Medium
                        }
                    }
                    StylePreview {
                        group: scene.group.name
                        example: scene.ruled && card.picked ? card.modelData.ruled : card.modelData.example
                        firstName: scene.firstName
                        border.width: card.picked || card.visualFocus ? 2 : 1
                        border.color: card.picked || card.visualFocus ? theme.accent : theme.colors.border1
                    }
                }
            }
        }
    }

    StageText {
        objectName: "stylesNotice"
        visible: scene.notice.length > 0
        x: 134
        y: 600
        width: 912
        color: theme.colors.muted
        font.pixelSize: 16
        text: scene.notice
    }

    Row {
        visible: scene.notice.length === 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: 589
        spacing: 12

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Add your own instructions later in Styles. Try one:"
            color: theme.colors.muted
            font.pixelSize: 16
        }
        TextLink {
            id: rule
            objectName: "stylesRule"
            height: 38
            leftPadding: 16
            rightPadding: 16
            enabled: !scene.saving
            checkable: true
            checked: scene.ruled
            text: (scene.ruled ? "✓  " : "○  ") + "“" + scene.group.rule + "”"
            ToolTip.text: "Shows this instruction on the style you picked. Add your own in Styles."
            ToolTip.visible: hovered
            onClicked: scene.ruled = !scene.ruled
            background: Rectangle {
                radius: height / 2
                color: scene.ruled ? theme.colors.accentWash : theme.colors.surface2
                border.width: rule.visualFocus ? 2 : 1
                border.color: rule.visualFocus || scene.ruled ? theme.accent : theme.colors.border1
            }
        }
    }

    ActionButton {
        objectName: "stylesNext"
        x: 480
        y: 672
        enabled: !scene.saving
        text: scene.saving ? "Saving…" : scene.notSaved || Object.keys(scene.choices).length === 0
              ? "Continue" : "Use these styles"
        onClicked: scene.proceed()
    }

    TextLink {
        objectName: "stageBack"
        Accessible.name: "← Back"
        x: 0
        y: 700
        width: 100
        height: 36
        enabled: scene.navigable
        text: "← Back"
        onClicked: scene.backRequested()
    }
    TextLink {
        objectName: "stageSkip"
        Accessible.name: "Skip for now"
        x: 1020
        y: 700
        width: 140
        height: 36
        enabled: scene.navigable
        text: "Skip for now"
        onClicked: scene.skipRequested()
    }
}
