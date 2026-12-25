import QtQuick
import "Languages.mjs" as Data

// "Your languages. Your voice."
Item {
    id: scene

    property var settings: ({})
    property string owner
    property var globalRomanize: null // null until the account's styles load

    property string primary
    property string secondary
    property bool romanize: true
    property bool scriptEdited: false
    property string openPicker // "", "primary" or "secondary"

    readonly property bool englishOnly: Data.englishOnly(primary, secondary)

    signal next(var choice)

    width: 1180
    height: 760

    function follow() {
        if (!scriptEdited)
            romanize = Data.shownRomanize(settings, owner, globalRomanize);
    }

    function pick(isSecondary, code) {
        if (isSecondary) {
            secondary = code;
        } else {
            primary = code;
            if (secondary === code)
                secondary = "";
        }
        openPicker = "";
    }

    onGlobalRomanizeChanged: follow()
    onSettingsChanged: follow()
    Component.onCompleted: {
        const initial = Data.defaults(settings);
        primary = initial.primary;
        secondary = initial.secondary;
        follow();
    }

    StageText {
        objectName: "languageHeading"
        x: 165
        y: 64
        width: 850
        heading: true
        text: "Your languages. Your voice."
    }
    StageText {
        x: 165
        y: 133
        width: 850
        color: theme.colors.muted
        text: "Speak naturally, in one language or a mix. Kivi will write it down.\nTell us the languages you use most."
    }
    Text {
        x: 244
        y: 238
        text: "Primary language"
        color: theme.colors.muted
        font.pixelSize: 16
    }
    Text {
        x: 612
        y: 238
        text: "Second language · optional"
        color: theme.colors.muted
        font.pixelSize: 16
    }

    Item {
        visible: !scene.englishOnly

        StageText {
            objectName: "scriptHeading"
            x: 230
            y: 391
            width: 720
            text: "How should your words look?"
        }
        Rectangle {
            x: 356
            y: 427
            width: 468
            height: 58
            radius: height / 2
            color: theme.colors.surface1

            Row {
                x: 4
                y: 4
                spacing: 4

                Repeater {
                    model: [true, false]

                    TextLink {
                        id: script
                        required property bool modelData
                        readonly property bool picked: scene.romanize === modelData

                        objectName: modelData ? "englishLetters" : "nativeScript"
                        width: 228
                        height: 50
                        checkable: true
                        checked: picked
                        text: (picked ? "✓  " : "") + (modelData ? "English letters" : "Native script")
                        onClicked: {
                            scene.romanize = modelData;
                            scene.scriptEdited = true;
                        }
                        background: Rectangle {
                            radius: height / 2
                            color: script.picked ? theme.colors.surface2 : "transparent"
                            border.width: script.visualFocus ? 2 : script.picked ? 1 : 0
                            border.color: script.visualFocus ? theme.accent : theme.colors.border1
                        }
                    }
                }
            }
        }
    }
    StageText {
        objectName: "languageExample"
        x: 230
        y: scene.englishOnly ? 435 : 510
        width: 720
        font.pixelSize: 24
        text: Data.example(scene.primary, scene.secondary, scene.romanize)
    }

    ActionButton {
        objectName: "languageNext"
        x: 480
        y: 672
        text: "Continue"
        onClicked: scene.next(Data.choice(scene.primary, scene.secondary, scene.romanize,
                                          Data.scriptBaseline(scene.settings, scene.owner, scene.globalRomanize)))
    }

    MouseArea {
        anchors.fill: parent
        visible: scene.openPicker.length > 0
        onClicked: scene.openPicker = ""
    }

    LanguagePicker {
        x: 226
        y: 270
        value: scene.primary
        primary: scene.primary
        open: scene.openPicker === "primary"
        onToggled: scene.openPicker = open ? "" : "primary"
        onDismissed: scene.openPicker = ""
        onChosen: code => scene.pick(false, code)
    }
    LanguagePicker {
        x: 594
        y: 270
        secondary: true
        value: scene.secondary
        primary: scene.primary
        open: scene.openPicker === "secondary"
        onToggled: scene.openPicker = open ? "" : "secondary"
        onDismissed: scene.openPicker = ""
        onChosen: code => scene.pick(true, code)
    }
}
