import QtQuick
import "Chords.mjs" as Chords

// Records a new talk or Hey Kivi shortcut.
FocusScope {
    id: picker

    property bool heyKivi: false
    property string chord
    property string other
    property string desktop
    property string note

    readonly property string fallback: heyKivi ? Chords.defaultHeyKivi(desktop) : Chords.defaultTalk(desktop)

    signal chosen(string chord)
    signal done()

    width: 1180
    height: 760

    function apply(candidate) {
        note = Chords.refusal(candidate, heyKivi, other, desktop);
        if (note)
            return;
        chord = candidate;
        chosen(candidate);
    }

    Rectangle {
        x: 300
        y: 420 - height / 2
        width: 580
        height: form.height + 72
        radius: Math.min(12, theme.radius + 4)
        color: theme.colors.surface2
        border.width: 1
        border.color: theme.colors.border1

        Column {
            id: form
            y: 36
            width: parent.width
            spacing: 14

            StageText {
                objectName: "keyPickerTitle"
                width: parent.width
                heading: true
                font.pixelSize: 32
                text: picker.heyKivi ? "Choose your Hey Kivi key." : "Choose your Kivi key."
            }
            StageText {
                width: parent.width
                color: theme.colors.muted
                text: "Press the shortcut you want now.\nChoose separate shortcuts for dictation and Hey Kivi."
            }
            Rectangle {
                id: capture
                objectName: "keyPickerCapture"

                // A modifier alone counts once it is let go with nothing else.
                property string alone

                anchors.horizontalCenter: parent.horizontalCenter
                width: 380
                height: 112
                radius: Math.min(14, theme.radius + 6)
                color: theme.colors.surface1
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? theme.accent : theme.colors.border1
                focus: true
                activeFocusOnTab: true

                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Escape || event.key === Qt.Key_Tab || event.isAutoRepeat)
                        return;
                    event.accepted = true;
                    const next = Chords.captured(event.key, event.modifiers, event.nativeVirtualKey);
                    alone = Chords.isModifier(event.key) ? next : "";
                    if (!alone && next)
                        picker.apply(next);
                }
                Keys.onReleased: event => {
                    if (event.isAutoRepeat || !alone || !Chords.isModifier(event.key))
                        return;
                    event.accepted = true;
                    const released = alone;
                    alone = "";
                    picker.apply(released);
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: capture.forceActiveFocus()
                }
                ChordKeys {
                    anchors.centerIn: parent
                    chord: picker.chord
                }
            }
            StageText {
                objectName: "keyPickerNote"
                x: 60
                width: 460
                height: Math.max(implicitHeight, 22)
                color: theme.colors.error
                font.pixelSize: 16
                text: picker.note
            }
            TextLink {
                objectName: "keyPickerReset"
                anchors.horizontalCenter: parent.horizontalCenter
                accent: true
                text: "Reset to " + picker.fallback
                onClicked: picker.apply(picker.fallback)
            }
            ActionButton {
                objectName: "keyPickerDone"
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Done"
                onClicked: picker.done()
            }
        }
    }
}
