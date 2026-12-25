import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

SettingsPane {
    id: pane
    title: "Shortcuts"

    // HotkeySettings.
    property var model: null
    property bool reduceMotion: false
    // What this desktop cannot bind or deliver, if anything.
    property string bindingStatus: ""
    // While true, global and paste-last shortcuts must be paused.
    signal captureActiveChanged(bool active)

    // A pane closed mid-capture must still give the global shortcuts back.
    Component.onDestruction: if (kiviField.capturing || heyKiviField.capturing || pasteLastField.capturing)
                                 captureActiveChanged(false)

    component Note: Label {
        visible: text !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        Layout.bottomMargin: 14
        color: theme.colors.stateError
        font.pixelSize: 13
        wrapMode: Text.Wrap
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    component Field: HotkeyCaptureField {
        catalog: pane.model
        sentenceCase: true
        reduceMotion: pane.reduceMotion
        onCaptureActiveChanged: active => { if (pane) pane.captureActiveChanged(active); }
    }

    Connections {
        target: pane.model
        function onNotePrompted(row) {
            const note = row === "talk" ? kiviNote : heyKiviNote;
            Qt.callLater(() => {
                if (note.visible)
                    pane.reveal(note);
            });
        }
    }

    SettingsSection {
        title: "The Kivi key"

        SettingsRow {
            objectName: "Settings.Control.kivi_key"
            label: "Kivi key"
            caption: "Hold to dictate or talk anywhere."

            Field {
                id: kiviField
                objectName: "kiviKeyField"
                chord: pane.model ? pane.model.talkChord : ""
                onVerdict: verdict => pane.model.captureVerdict("talk", verdict)
                onChordCommitted: chord => pane.model.commitTalk(chord)
            }
            SettingsButton {
                objectName: "resetKiviKey"
                text: "Reset"
                Accessible.name: "Reset Kivi key"
                ToolTip.visible: hovered
                ToolTip.text: pane.model ? pane.model.resetTooltip : ""
                onClicked: pane.model.resetTalk()
            }
        }
        Note {
            id: kiviNote
            objectName: "Settings.Note.kivi_key"
            text: pane.model ? pane.model.kiviNote : ""
        }

        SettingsRow {
            objectName: "Settings.Control.hey_kivi_key"
            label: "“Hey Kivi” mode"
            caption: "Hold this shortcut to talk or edit anywhere with Hey Kivi."
            info: "Hold this shortcut to talk to or edit with Hey Kivi, anywhere. Experimental."

            Field {
                id: heyKiviField
                objectName: "heyKiviField"
                chord: pane.model ? pane.model.heyKiviChord : ""
                onVerdict: verdict => pane.model.captureVerdict("heyKivi", verdict)
                onChordCommitted: chord => pane.model.commitHeyKivi(chord)
            }
            SettingsButton {
                objectName: "clearHeyKiviKey"
                visible: pane.model !== null && pane.model.heyKiviChord !== ""
                text: "Clear"
                Accessible.name: "Clear Hey Kivi key"
                onClicked: pane.model.clearHeyKivi()
            }
        }
        Note {
            id: heyKiviNote
            objectName: "Settings.Note.hey_kivi_key"
            text: pane.model ? pane.model.heyKiviNote : ""
        }

        SettingsRow {
            objectName: "Settings.Control.cancel_take"
            label: "Cancel take"
            caption: "Throw away a take while you're still talking."

            Keycap {
                objectName: "escKeycap"
                visible: pane.model !== null && pane.model.escapeCancelsTake
                label: "esc"
            }
            Label {
                visible: pane.model !== null && pane.model.escapeCancelsTake
                Layout.leftMargin: 2
                Layout.rightMargin: 2
                text: "or"
                color: theme.colors.inkTertiary
                font.pixelSize: 13
            }
            Keycap {
                objectName: "doubleTapKeycap"
                label: pane.model ? pane.model.doubleTapKeycap : ""
            }
        }
        SettingsRow {
            objectName: "Settings.Control.use_esc_to_cancel"
            label: "Use esc to cancel"
            caption: pane.model ? pane.model.escapeCaption : ""

            SettingsSwitch {
                objectName: "escapeSwitch"
                Accessible.name: "Use esc to cancel"
                on: pane.model !== null && pane.model.escapeCancelsTake
                onRequested: value => pane.model.setEscapeCancelsTake(value)
            }
        }
    }

    SettingsSection {
        title: "Text"

        SettingsRow {
            objectName: "Settings.Control.paste_last_content"
            label: "Paste last content"
            caption: "Re-insert your last Kivi text where the cursor is."

            ColumnLayout {
                spacing: 5

                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: 6

                    Field {
                        id: pasteLastField
                        objectName: "pasteLastField"
                        Accessible.name: "Paste last content shortcut"
                        chord: pane.model ? pane.model.pasteLastChord : ""
                        onChordCommitted: chord => pane.model.commitPasteLast(chord)
                    }
                    SettingsButton {
                        objectName: "clearPasteLast"
                        visible: pane.model !== null && pane.model.pasteLastChord !== ""
                        text: "Clear"
                        Accessible.name: "Clear paste last content shortcut"
                        onClicked: pane.model.clearPasteLast()
                    }
                }
                Label {
                    objectName: "pasteLastMessage"
                    visible: text !== ""
                    Layout.fillWidth: true
                    Layout.maximumWidth: 240
                    Layout.preferredWidth: 240
                    text: pane.model ? pane.model.pasteLastMessage : ""
                    color: theme.colors.stateError
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Label {
        objectName: "bindingStatus"
        visible: pane.bindingStatus !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 10
        text: pane.bindingStatus
        color: theme.colors.inkSecondary
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
}
